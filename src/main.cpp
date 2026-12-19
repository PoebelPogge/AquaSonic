#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <PubSubClient.h>
#include <cmath>
#include <cstdlib>
#include <cstring>

#if !__has_include("secrets.h")
#error "include/secrets.h fehlt! Bitte include/secrets.h.example nach include/secrets.h kopieren und Zugangsdaten eintragen."
#endif
#include "secrets.h"
#include "web_ui.h"

// NodeMCU V3 (ESP8266) <-> AJ-SR04M (Standard-Modus, R19 offen)
// TRIG / RX -> D5 (GPIO14)
// ECHO / TX -> D6 (GPIO12)  -- bei 5V (VU) nur ueber Spannungsteiler 10k / 20k!
constexpr uint8_t TRIG_PIN = D5;
constexpr uint8_t ECHO_PIN = D6;

// Hostname (erreichbar unter http://aquasonic.local)
constexpr char HOSTNAME[] = "aquasonic";

// Timeout fuer pulseIn in Mikrosekunden (~30 ms entspricht ca. 5 m Reichweite)
constexpr unsigned long PULSE_TIMEOUT_US = 30000;

// Schallgeschwindigkeit bei ~20 C: ca. 0,0343 cm/us (Hin- und Rueckweg -> / 2)
constexpr float CM_PER_US = 0.0343f / 2.0f;

// Messintervall in Millisekunden (nicht-blockierend, damit Webserver & MQTT fluessig bleiben)
constexpr unsigned long MEASURE_INTERVAL_MS = 500;

// MQTT-Intervalle
constexpr unsigned long MQTT_PUBLISH_INTERVAL_MS = 10000;
constexpr unsigned long MQTT_RETRY_INTERVAL_MS = 10000;

// MQTT-Topics
constexpr char TOPIC_AVAILABILITY[] = "aquasonic/availability";
constexpr char TOPIC_STATE[] = "aquasonic/state";
constexpr char TOPIC_MIN_DIST_STATE[] = "aquasonic/number/min_dist/state";
constexpr char TOPIC_MIN_DIST_SET[] = "aquasonic/number/min_dist/set";
constexpr char TOPIC_MAX_DIST_STATE[] = "aquasonic/number/max_dist/state";
constexpr char TOPIC_MAX_DIST_SET[] = "aquasonic/number/max_dist/set";

// Rollierender Median-Filter gegen Ausreisser (Wellen, Tropfen, Kondensation)
constexpr size_t MEDIAN_WINDOW = 5;
constexpr uint8_t MAX_CONSECUTIVE_MISSES = 3;

// Maximale Wartezeit beim initialen WLAN-Verbindungsaufbau
constexpr unsigned long WIFI_TIMEOUT_MS = 20000;

// Dauerhafte Kalibrierdaten im EEPROM
constexpr uint32_t CONFIG_MAGIC = 0xA05A0001UL;
constexpr float DEFAULT_MIN_DIST_CM = 30.0f;   // 100 % voll
constexpr float DEFAULT_MAX_DIST_CM = 230.0f;  // 0 % leer
constexpr float DEFAULT_CAPACITY_L = 0.0f;     // 0 = Literanzeige aus

struct Config {
  uint32_t magic;
  float minDistCm;
  float maxDistCm;
  float capacityLiters;
};

Config config;
ESP8266WebServer server(80);
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

char chipIdHex[12];
bool serverStarted = false;
bool mdnsStarted = false;
bool wifiWasConnected = false;

unsigned long lastMeasureMs = 0;
unsigned long lastMqttPublishMs = 0;
unsigned long lastMqttAttemptMs = 0;
bool lastMeasurementValid = false;
float lastRawDistanceCm = 0.0f;
float lastDistanceCm = 0.0f;

float sampleBuf[MEDIAN_WINDOW];
size_t sampleCount = 0;
size_t sampleIdx = 0;
uint8_t consecutiveMisses = 0;

bool isMqttConfigured() {
  return (MQTT_HOST[0] != '\0') && (strcmp(MQTT_HOST, "DEIN_MQTT_BROKER") != 0);
}

void saveConfig() {
  config.magic = CONFIG_MAGIC;
  EEPROM.put(0, config);
  EEPROM.commit();
}

void loadConfig() {
  EEPROM.begin(sizeof(Config));
  EEPROM.get(0, config);

  bool valid = (config.magic == CONFIG_MAGIC) &&
               std::isfinite(config.minDistCm) &&
               std::isfinite(config.maxDistCm) &&
               std::isfinite(config.capacityLiters) &&
               config.minDistCm >= 0.0f &&
               config.maxDistCm <= 600.0f &&
               config.maxDistCm > config.minDistCm + 1.0f &&
               config.capacityLiters >= 0.0f &&
               config.capacityLiters <= 1000000.0f;

  if (!valid) {
    config.magic = CONFIG_MAGIC;
    config.minDistCm = DEFAULT_MIN_DIST_CM;
    config.maxDistCm = DEFAULT_MAX_DIST_CM;
    config.capacityLiters = DEFAULT_CAPACITY_L;
    saveConfig();
    Serial.println("Kalibrierung: Standardwerte geladen (bitte im Web-Interface oder HA anpassen).");
  } else {
    Serial.print("Kalibrierung geladen: 100%=");
    Serial.print(config.minDistCm, 1);
    Serial.print(" cm | 0%=");
    Serial.print(config.maxDistCm, 1);
    Serial.print(" cm | Volumen=");
    Serial.print(config.capacityLiters, 0);
    Serial.println(" L");
  }
}

float calculateFillPercent(float distCm) {
  float span = config.maxDistCm - config.minDistCm;
  if (span <= 0.0f) {
    return 0.0f;
  }
  float pct = ((config.maxDistCm - distCm) / span) * 100.0f;
  if (pct < 0.0f) return 0.0f;
  if (pct > 100.0f) return 100.0f;
  return pct;
}

float computeMedian() {
  float sorted[MEDIAN_WINDOW];
  for (size_t i = 0; i < sampleCount; ++i) {
    sorted[i] = sampleBuf[i];
  }
  for (size_t i = 1; i < sampleCount; ++i) {
    float key = sorted[i];
    size_t j = i;
    while (j > 0 && sorted[j - 1] > key) {
      sorted[j] = sorted[j - 1];
      --j;
    }
    sorted[j] = key;
  }
  size_t mid = sampleCount / 2;
  if (sampleCount % 2 == 1) {
    return sorted[mid];
  }
  return (sorted[mid - 1] + sorted[mid]) / 2.0f;
}

bool parseFloatStr(const char* raw, float& out) {
  if (!raw) {
    return false;
  }
  String s(raw);
  s.trim();
  s.replace(',', '.');
  if (s.length() == 0) {
    return false;
  }
  char* endPtr = nullptr;
  float val = strtof(s.c_str(), &endPtr);
  if (endPtr == s.c_str() || *endPtr != '\0' || !std::isfinite(val)) {
    return false;
  }
  out = val;
  return true;
}

bool parseFloatArg(const char* name, float& out) {
  if (!server.hasArg(name)) {
    return false;
  }
  return parseFloatStr(server.arg(name).c_str(), out);
}

void publishMqttConfigState() {
  if (!mqttClient.connected()) {
    return;
  }
  char valBuf[16];
  snprintf(valBuf, sizeof(valBuf), "%.1f", config.minDistCm);
  mqttClient.publish(TOPIC_MIN_DIST_STATE, valBuf, true);

  snprintf(valBuf, sizeof(valBuf), "%.1f", config.maxDistCm);
  mqttClient.publish(TOPIC_MAX_DIST_STATE, valBuf, true);
}

void publishMqttMeasurement() {
  if (!mqttClient.connected()) {
    return;
  }
  char distBuf[16];
  char pctBuf[16];
  char litersBuf[16];

  if (lastMeasurementValid) {
    float pct = calculateFillPercent(lastDistanceCm);
    snprintf(distBuf, sizeof(distBuf), "%.1f", lastDistanceCm);
    snprintf(pctBuf, sizeof(pctBuf), "%.1f", pct);
    if (config.capacityLiters > 0.0f) {
      float liters = (pct / 100.0f) * config.capacityLiters;
      snprintf(litersBuf, sizeof(litersBuf), "%.1f", liters);
    } else {
      snprintf(litersBuf, sizeof(litersBuf), "null");
    }
  } else {
    snprintf(distBuf, sizeof(distBuf), "null");
    snprintf(pctBuf, sizeof(pctBuf), "null");
    snprintf(litersBuf, sizeof(litersBuf), "null");
  }

  char payload[256];
  int n = snprintf(
    payload,
    sizeof(payload),
    "{\"fill_percent\":%s,\"liters\":%s,\"distance_cm\":%s,"
    "\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f,\"valid\":%s}",
    pctBuf,
    litersBuf,
    distBuf,
    config.minDistCm,
    config.maxDistCm,
    config.capacityLiters,
    lastMeasurementValid ? "true" : "false"
  );
  if (n > 0 && n < static_cast<int>(sizeof(payload))) {
    mqttClient.publish(TOPIC_STATE, payload, false);
  }
}

void publishHaDiscovery() {
  char payload[640];
  char topic[96];

  // Device-Block wird in allen vier Discovery-Payloads wiederverwendet
  char device[160];
  snprintf(
    device,
    sizeof(device),
    "{\"identifiers\":[\"aquasonic_%s\"],\"name\":\"AquaSonic\","
    "\"model\":\"NodeMCU V3 + AJ-SR04M\",\"manufacturer\":\"DIY\"}",
    chipIdHex
  );

  // 1. Sensor: Fuellstand in %
  snprintf(topic, sizeof(topic), "homeassistant/sensor/aquasonic_%s_fill_percent/config", chipIdHex);
  int n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Füllstand\",\"unique_id\":\"aquasonic_%s_fill_percent\","
    "\"state_topic\":\"%s\","
    "\"value_template\":\"{{ value_json.fill_percent if value_json.valid else none }}\","
    "\"unit_of_measurement\":\"%%\",\"state_class\":\"measurement\","
    "\"icon\":\"mdi:water-percent\",\"availability_topic\":\"%s\",\"device\":%s}",
    chipIdHex,
    TOPIC_STATE,
    TOPIC_AVAILABILITY,
    device
  );
  if (n > 0 && n < static_cast<int>(sizeof(payload))) {
    mqttClient.publish(topic, payload, true);
  }

  // 2. Sensor: Fuellmenge in Litern
  snprintf(topic, sizeof(topic), "homeassistant/sensor/aquasonic_%s_liters/config", chipIdHex);
  n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Füllmenge\",\"unique_id\":\"aquasonic_%s_liters\","
    "\"state_topic\":\"%s\","
    "\"value_template\":\"{{ value_json.liters if (value_json.valid and value_json.liters is not none) else none }}\","
    "\"unit_of_measurement\":\"L\",\"device_class\":\"volume_storage\","
    "\"state_class\":\"measurement\",\"icon\":\"mdi:water\","
    "\"availability_topic\":\"%s\",\"device\":%s}",
    chipIdHex,
    TOPIC_STATE,
    TOPIC_AVAILABILITY,
    device
  );
  if (n > 0 && n < static_cast<int>(sizeof(payload))) {
    mqttClient.publish(topic, payload, true);
  }

  // 3. Number: Minimaldistanz (100 % voll)
  snprintf(topic, sizeof(topic), "homeassistant/number/aquasonic_%s_min_dist/config", chipIdHex);
  n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Minimaldistanz (100%%)\",\"unique_id\":\"aquasonic_%s_min_dist_cm\","
    "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
    "\"min\":0,\"max\":600,\"step\":0.1,\"mode\":\"box\","
    "\"unit_of_measurement\":\"cm\",\"entity_category\":\"config\","
    "\"icon\":\"mdi:arrow-collapse-up\",\"availability_topic\":\"%s\",\"device\":%s}",
    chipIdHex,
    TOPIC_MIN_DIST_STATE,
    TOPIC_MIN_DIST_SET,
    TOPIC_AVAILABILITY,
    device
  );
  if (n > 0 && n < static_cast<int>(sizeof(payload))) {
    mqttClient.publish(topic, payload, true);
  }

  // 4. Number: Maximaldistanz (0 % leer)
  snprintf(topic, sizeof(topic), "homeassistant/number/aquasonic_%s_max_dist/config", chipIdHex);
  n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Maximaldistanz (0%%)\",\"unique_id\":\"aquasonic_%s_max_dist_cm\","
    "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
    "\"min\":1,\"max\":600,\"step\":0.1,\"mode\":\"box\","
    "\"unit_of_measurement\":\"cm\",\"entity_category\":\"config\","
    "\"icon\":\"mdi:arrow-collapse-down\",\"availability_topic\":\"%s\",\"device\":%s}",
    chipIdHex,
    TOPIC_MAX_DIST_STATE,
    TOPIC_MAX_DIST_SET,
    TOPIC_AVAILABILITY,
    device
  );
  if (n > 0 && n < static_cast<int>(sizeof(payload))) {
    mqttClient.publish(topic, payload, true);
  }
}

void mqttCallback(char* topic, uint8_t* payload, unsigned int length) {
  char msg[32];
  unsigned int copyLen = (length < sizeof(msg) - 1) ? length : (sizeof(msg) - 1);
  memcpy(msg, payload, copyLen);
  msg[copyLen] = '\0';

  float val = 0.0f;
  if (!parseFloatStr(msg, val)) {
    Serial.print("MQTT: Ungueltiger Wert empfangen auf ");
    Serial.print(topic);
    Serial.print(": ");
    Serial.println(msg);
    publishMqttConfigState();
    return;
  }

  if (strcmp(topic, TOPIC_MIN_DIST_SET) == 0) {
    if (val >= 0.0f && val < config.maxDistCm - 1.0f) {
      config.minDistCm = val;
      saveConfig();
      Serial.print("MQTT: Neue Minimaldistanz (100%): ");
      Serial.print(config.minDistCm, 1);
      Serial.println(" cm");
    } else {
      Serial.println("MQTT: Minimaldistanz abgelehnt (muss >= 0 und < max - 1 cm sein).");
    }
    publishMqttConfigState();
    publishMqttMeasurement();
  } else if (strcmp(topic, TOPIC_MAX_DIST_SET) == 0) {
    if (val <= 600.0f && val > config.minDistCm + 1.0f) {
      config.maxDistCm = val;
      saveConfig();
      Serial.print("MQTT: Neue Maximaldistanz (0%): ");
      Serial.print(config.maxDistCm, 1);
      Serial.println(" cm");
    } else {
      Serial.println("MQTT: Maximaldistanz abgelehnt (muss <= 600 und > min + 1 cm sein).");
    }
    publishMqttConfigState();
    publishMqttMeasurement();
  }
}

void handleMqtt() {
  if (!isMqttConfigured() || WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (mqttClient.connected()) {
    mqttClient.loop();
    return;
  }

  unsigned long now = millis();
  if (lastMqttAttemptMs != 0 && now - lastMqttAttemptMs < MQTT_RETRY_INTERVAL_MS) {
    return;
  }
  lastMqttAttemptMs = now;

  char clientId[32];
  snprintf(clientId, sizeof(clientId), "aquasonic-%s", chipIdHex);

  bool ok = false;
  if (MQTT_USER[0] != '\0') {
    ok = mqttClient.connect(clientId, MQTT_USER, MQTT_PASSWORD,
                            TOPIC_AVAILABILITY, 0, true, "offline");
  } else {
    ok = mqttClient.connect(clientId, TOPIC_AVAILABILITY, 0, true, "offline");
  }

  if (ok) {
    Serial.println("MQTT verbunden! Sende Home Assistant Discovery...");
    mqttClient.publish(TOPIC_AVAILABILITY, "online", true);
    mqttClient.subscribe(TOPIC_MIN_DIST_SET);
    mqttClient.subscribe(TOPIC_MAX_DIST_SET);
    publishHaDiscovery();
    publishMqttConfigState();
    publishMqttMeasurement();
    lastMqttPublishMs = now;
  } else {
    Serial.print("MQTT-Verbindung fehlgeschlagen (rc=");
    Serial.print(mqttClient.state());
    Serial.println("). Naechster Versuch in 10 s.");
  }
}

void sendConfigJson(int statusCode, bool includeOk) {
  char buf[192];
  if (includeOk) {
    snprintf(
      buf,
      sizeof(buf),
      "{\"ok\":true,\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f}",
      config.minDistCm,
      config.maxDistCm,
      config.capacityLiters
    );
  } else {
    snprintf(
      buf,
      sizeof(buf),
      "{\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f}",
      config.minDistCm,
      config.maxDistCm,
      config.capacityLiters
    );
  }
  server.sendHeader("Cache-Control", "no-store");
  server.send(statusCode, "application/json; charset=utf-8", buf);
}

void handleApiDistance() {
  char distBuf[16];
  char rawBuf[16];
  char pctBuf[16];
  char litersBuf[16];

  if (lastMeasurementValid) {
    float pct = calculateFillPercent(lastDistanceCm);
    snprintf(distBuf, sizeof(distBuf), "%.1f", lastDistanceCm);
    snprintf(rawBuf, sizeof(rawBuf), "%.1f", lastRawDistanceCm);
    snprintf(pctBuf, sizeof(pctBuf), "%.1f", pct);
    if (config.capacityLiters > 0.0f) {
      float liters = (pct / 100.0f) * config.capacityLiters;
      snprintf(litersBuf, sizeof(litersBuf), "%.1f", liters);
    } else {
      snprintf(litersBuf, sizeof(litersBuf), "null");
    }
  } else {
    snprintf(distBuf, sizeof(distBuf), "null");
    snprintf(rawBuf, sizeof(rawBuf), "null");
    snprintf(pctBuf, sizeof(pctBuf), "null");
    snprintf(litersBuf, sizeof(litersBuf), "null");
  }

  const char* mqttStatus = !isMqttConfigured() ? "disabled"
                           : mqttClient.connected() ? "connected"
                                                    : "disconnected";

  char buf[360];
  snprintf(
    buf,
    sizeof(buf),
    "{\"distance_cm\":%s,\"raw_distance_cm\":%s,\"fill_percent\":%s,\"liters\":%s,"
    "\"valid\":%s,\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f,"
    "\"mqtt\":\"%s\",\"rssi\":%d,\"uptime_s\":%lu,\"ip\":\"%s\"}",
    distBuf,
    rawBuf,
    pctBuf,
    litersBuf,
    lastMeasurementValid ? "true" : "false",
    config.minDistCm,
    config.maxDistCm,
    config.capacityLiters,
    mqttStatus,
    WiFi.RSSI(),
    millis() / 1000UL,
    WiFi.localIP().toString().c_str()
  );

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json; charset=utf-8", buf);
}

void handleApiConfigPost() {
  float minDist = 0.0f;
  float maxDist = 0.0f;
  float capLiters = 0.0f;

  if (!parseFloatArg("min_dist_cm", minDist) ||
      !parseFloatArg("max_dist_cm", maxDist) ||
      !parseFloatArg("capacity_liters", capLiters)) {
    server.send(400, "application/json; charset=utf-8",
                "{\"ok\":false,\"error\":\"Ungueltige Zahlenwerte.\"}");
    return;
  }

  if (minDist < 0.0f || maxDist > 600.0f) {
    server.send(400, "application/json; charset=utf-8",
                "{\"ok\":false,\"error\":\"Distanzen muessen zwischen 0 und 600 cm liegen.\"}");
    return;
  }

  if (maxDist <= minDist + 1.0f) {
    server.send(400, "application/json; charset=utf-8",
                "{\"ok\":false,\"error\":\"Maximaldistanz muss groesser als Minimaldistanz (+1 cm) sein.\"}");
    return;
  }

  if (capLiters < 0.0f || capLiters > 1000000.0f) {
    server.send(400, "application/json; charset=utf-8",
                "{\"ok\":false,\"error\":\"Nutzvolumen muss zwischen 0 und 1000000 L liegen.\"}");
    return;
  }

  config.minDistCm = minDist;
  config.maxDistCm = maxDist;
  config.capacityLiters = capLiters;
  saveConfig();

  Serial.print("Neue Kalibrierung gespeichert: 100%=");
  Serial.print(config.minDistCm, 1);
  Serial.print(" cm | 0%=");
  Serial.print(config.maxDistCm, 1);
  Serial.print(" cm | Volumen=");
  Serial.print(config.capacityLiters, 0);
  Serial.println(" L");

  // Home Assistant sofort synchron halten
  publishMqttConfigState();
  publishMqttMeasurement();

  sendConfigJson(200, true);
}

void startNetworkServices() {
  if (!serverStarted) {
    server.on("/", HTTP_GET, []() {
      server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
    });
    server.on("/api/distance", HTTP_GET, handleApiDistance);
    server.on("/api/config", HTTP_GET, []() {
      sendConfigJson(200, false);
    });
    server.on("/api/config", HTTP_POST, handleApiConfigPost);
    server.onNotFound([]() {
      server.send(404, "text/plain; charset=utf-8", "Nicht gefunden");
    });

    server.begin();
    serverStarted = true;
    Serial.println("Webserver gestartet auf Port 80");
  }

  mdnsStarted = MDNS.begin(HOSTNAME);
  if (mdnsStarted) {
    MDNS.addService("http", "tcp", 80);
    Serial.print("Web-Interface: http://");
    Serial.print(HOSTNAME);
    Serial.print(".local  oder  http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.print("Web-Interface: http://");
    Serial.println(WiFi.localIP());
  }
}

void connectToWifi() {
  if (strcmp(WIFI_SSID, "DEIN_WLAN_NAME") == 0) {
    Serial.println("WLAN: Bitte zuerst deine Zugangsdaten in include/secrets.h eintragen!");
    return;
  }

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.hostname(HOSTNAME);

  Serial.print("WLAN: Verbinde mit ");
  Serial.print(WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long startMs = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startMs < WIFI_TIMEOUT_MS) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();

  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    Serial.print("WLAN verbunden! IP: ");
    Serial.print(WiFi.localIP());
    Serial.print(" | RSSI: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
    startNetworkServices();
  } else {
    wifiWasConnected = false;
    Serial.println("WLAN: Keine Verbindung (Timeout). Messung laeuft lokal weiter.");
  }
}

void logWifiStatusChange() {
  bool isConnected = (WiFi.status() == WL_CONNECTED);
  if (isConnected == wifiWasConnected) {
    return;
  }

  wifiWasConnected = isConnected;
  if (isConnected) {
    Serial.print("WLAN wieder verbunden! IP: ");
    Serial.print(WiFi.localIP());
    Serial.print(" | RSSI: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
    startNetworkServices();
  } else {
    Serial.println("WLAN-Verbindung verloren. Versuche automatisch neu zu verbinden...");
  }
}

void measureDistance() {
  // Sauberen 10 us Trigger-Puls senden
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  // Echo-Impulsdauer messen
  unsigned long durationUs = pulseIn(ECHO_PIN, HIGH, PULSE_TIMEOUT_US);

  if (durationUs == 0) {
    if (consecutiveMisses < 255) {
      ++consecutiveMisses;
    }
    if (consecutiveMisses >= MAX_CONSECUTIVE_MISSES) {
      lastMeasurementValid = false;
      sampleCount = 0;
      sampleIdx = 0;
    }
    Serial.println("Kein Echo (zu nah <20 cm, zu weit oder Verkabelung pruefen)");
    return;
  }

  consecutiveMisses = 0;
  lastRawDistanceCm = durationUs * CM_PER_US;

  sampleBuf[sampleIdx] = lastRawDistanceCm;
  sampleIdx = (sampleIdx + 1) % MEDIAN_WINDOW;
  if (sampleCount < MEDIAN_WINDOW) {
    ++sampleCount;
  }

  lastDistanceCm = computeMedian();
  lastMeasurementValid = true;

  float pct = calculateFillPercent(lastDistanceCm);
  Serial.print("Distanz: ");
  Serial.print(lastDistanceCm, 1);
  Serial.print(" cm (roh ");
  Serial.print(lastRawDistanceCm, 1);
  Serial.print(" cm) | Fuellstand: ");
  Serial.print(pct, 1);
  Serial.println(" %");
}

void setup() {
  Serial.begin(115200);
  delay(200);

  snprintf(chipIdHex, sizeof(chipIdHex), "%06x", ESP.getChipId());

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIG_PIN, LOW);

  Serial.println();
  Serial.println("========================================");
  Serial.println("AquaSonic - Zisternen-Fuellstandsmessung");
  Serial.println("TRIG: D5 (GPIO14) | ECHO: D6 (GPIO12)");
  Serial.print("Device-ID: aquasonic_");
  Serial.println(chipIdHex);
  Serial.println("Hinweis: Mindestabstand ca. 20 cm");
  Serial.println("========================================");

  loadConfig();

  if (isMqttConfigured()) {
    mqttClient.setServer(MQTT_HOST, MQTT_PORT);
    mqttClient.setBufferSize(1024);
    mqttClient.setCallback(mqttCallback);
    Serial.print("MQTT konfiguriert: ");
    Serial.print(MQTT_HOST);
    Serial.print(":");
    Serial.println(MQTT_PORT);
  } else {
    Serial.println("MQTT: Deaktiviert (MQTT_HOST in include/secrets.h nicht gesetzt).");
  }

  connectToWifi();
}

void loop() {
  logWifiStatusChange();

  if (serverStarted) {
    server.handleClient();
  }
  if (mdnsStarted) {
    MDNS.update();
  }

  handleMqtt();

  unsigned long now = millis();
  if (now - lastMeasureMs >= MEASURE_INTERVAL_MS) {
    lastMeasureMs = now;
    measureDistance();
  }

  if (mqttClient.connected() && now - lastMqttPublishMs >= MQTT_PUBLISH_INTERVAL_MS) {
    lastMqttPublishMs = now;
    publishMqttMeasurement();
  }
}
