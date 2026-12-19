#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <PubSubClient.h>
#include <cstdio>
#include <cstring>

#include "aquasonic_core.h"

#if !__has_include("secrets.h")
#error "include/secrets.h is missing! Copy include/secrets.h.example to include/secrets.h and fill in your credentials."
#endif
#include "secrets.h"
#include "web_ui.h"

using aquasonic::Config;

// NodeMCU V3 (ESP8266) <-> AJ-SR04M (default trigger/echo mode, R19 open)
// TRIG / RX -> D5 (GPIO14)
// ECHO / TX -> D6 (GPIO12)  -- use a 10k / 20k voltage divider when powered from 5V (VU)!
constexpr uint8_t TRIG_PIN = D5;
constexpr uint8_t ECHO_PIN = D6;

// Hostname (reachable at http://aquasonic.local)
constexpr char HOSTNAME[] = "aquasonic";

// pulseIn timeout in microseconds (~30 ms corresponds to ~5 m max range)
constexpr unsigned long PULSE_TIMEOUT_US = 30000;

// Speed of sound at ~20 C: approx. 0.0343 cm/us (round trip -> / 2)
constexpr float CM_PER_US = 0.0343f / 2.0f;

// Measurement interval in milliseconds (non-blocking to keep web server and MQTT responsive)
constexpr unsigned long MEASURE_INTERVAL_MS = 500;

// MQTT intervals
constexpr unsigned long MQTT_PUBLISH_INTERVAL_MS = 10000;
constexpr unsigned long MQTT_RETRY_INTERVAL_MS = 10000;

// MQTT topics
constexpr char TOPIC_AVAILABILITY[] = "aquasonic/availability";
constexpr char TOPIC_STATE[] = "aquasonic/state";
constexpr char TOPIC_MIN_DIST_STATE[] = "aquasonic/number/min_dist/state";
constexpr char TOPIC_MIN_DIST_SET[] = "aquasonic/number/min_dist/set";
constexpr char TOPIC_MAX_DIST_STATE[] = "aquasonic/number/max_dist/state";
constexpr char TOPIC_MAX_DIST_SET[] = "aquasonic/number/max_dist/set";

// Maximum wait time for the initial Wi-Fi connection attempt
constexpr unsigned long WIFI_TIMEOUT_MS = 20000;

Config config;
aquasonic::MedianFilter distanceFilter;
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

bool isMqttConfigured() {
  return (MQTT_HOST[0] != '\0') && (strcmp(MQTT_HOST, "YOUR_MQTT_BROKER") != 0);
}

void saveConfig() {
  config.magic = aquasonic::CONFIG_MAGIC;
  EEPROM.put(0, config);
  EEPROM.commit();
}

void loadConfig() {
  EEPROM.begin(sizeof(Config));
  EEPROM.get(0, config);

  if (!aquasonic::isStoredConfigValid(config)) {
    config = aquasonic::makeDefaultConfig();
    saveConfig();
    Serial.println("Calibration: loaded defaults (adjust via Web UI or Home Assistant).");
  } else {
    Serial.print("Calibration loaded: 100%=");
    Serial.print(config.minDistCm, 1);
    Serial.print(" cm | 0%=");
    Serial.print(config.maxDistCm, 1);
    Serial.print(" cm | capacity=");
    Serial.print(config.capacityLiters, 0);
    Serial.println(" L");
  }
}

bool parseFloatArg(const char* name, float& out) {
  if (!server.hasArg(name)) {
    return false;
  }
  return aquasonic::parseFloatStrict(server.arg(name).c_str(), out);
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
  char payload[256];
  if (aquasonic::formatMqttStateJson(payload, sizeof(payload), config,
                                     distanceFilter.isValid(),
                                     distanceFilter.value())) {
    mqttClient.publish(TOPIC_STATE, payload, false);
  }
}

void publishHaDiscovery() {
  char payload[640];
  char topic[96];

  char device[160];
  snprintf(
    device,
    sizeof(device),
    "{\"identifiers\":[\"aquasonic_%s\"],\"name\":\"AquaSonic\","
    "\"model\":\"NodeMCU V3 + AJ-SR04M\",\"manufacturer\":\"DIY\"}",
    chipIdHex
  );

  // 1. Sensor: Fill level (%)
  snprintf(topic, sizeof(topic), "homeassistant/sensor/aquasonic_%s_fill_percent/config", chipIdHex);
  int n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Fill Level\",\"unique_id\":\"aquasonic_%s_fill_percent\","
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

  // 2. Sensor: Volume (L)
  snprintf(topic, sizeof(topic), "homeassistant/sensor/aquasonic_%s_liters/config", chipIdHex);
  n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Volume\",\"unique_id\":\"aquasonic_%s_liters\","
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

  // 3. Number: Minimum distance (100% full)
  snprintf(topic, sizeof(topic), "homeassistant/number/aquasonic_%s_min_dist/config", chipIdHex);
  n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Min Distance (100%%)\",\"unique_id\":\"aquasonic_%s_min_dist_cm\","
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

  // 4. Number: Maximum distance (0% empty)
  snprintf(topic, sizeof(topic), "homeassistant/number/aquasonic_%s_max_dist/config", chipIdHex);
  n = snprintf(
    payload,
    sizeof(payload),
    "{\"name\":\"Max Distance (0%%)\",\"unique_id\":\"aquasonic_%s_max_dist_cm\","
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
  if (!aquasonic::parseFloatStrict(msg, val)) {
    Serial.print("MQTT: invalid value received on ");
    Serial.print(topic);
    Serial.print(": ");
    Serial.println(msg);
    publishMqttConfigState();
    return;
  }

  const char* errMsg = nullptr;
  if (strcmp(topic, TOPIC_MIN_DIST_SET) == 0) {
    if (aquasonic::isValidConfigValues(val, config.maxDistCm, config.capacityLiters, &errMsg)) {
      config.minDistCm = val;
      saveConfig();
      Serial.print("MQTT: updated min distance (100%): ");
      Serial.print(config.minDistCm, 1);
      Serial.println(" cm");
    } else {
      Serial.print("MQTT: min distance rejected: ");
      Serial.println(errMsg);
    }
    publishMqttConfigState();
    publishMqttMeasurement();
  } else if (strcmp(topic, TOPIC_MAX_DIST_SET) == 0) {
    if (aquasonic::isValidConfigValues(config.minDistCm, val, config.capacityLiters, &errMsg)) {
      config.maxDistCm = val;
      saveConfig();
      Serial.print("MQTT: updated max distance (0%): ");
      Serial.print(config.maxDistCm, 1);
      Serial.println(" cm");
    } else {
      Serial.print("MQTT: max distance rejected: ");
      Serial.println(errMsg);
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
    Serial.println("MQTT connected! Publishing Home Assistant discovery...");
    mqttClient.publish(TOPIC_AVAILABILITY, "online", true);
    mqttClient.subscribe(TOPIC_MIN_DIST_SET);
    mqttClient.subscribe(TOPIC_MAX_DIST_SET);
    publishHaDiscovery();
    publishMqttConfigState();
    publishMqttMeasurement();
    lastMqttPublishMs = now;
  } else {
    Serial.print("MQTT connection failed (rc=");
    Serial.print(mqttClient.state());
    Serial.println("). Retrying in 10 s.");
  }
}

void sendConfigJson(int statusCode, bool includeOk) {
  char buf[192];
  aquasonic::formatConfigJson(buf, sizeof(buf), config, includeOk);
  server.sendHeader("Cache-Control", "no-store");
  server.send(statusCode, "application/json; charset=utf-8", buf);
}

void handleApiDistance() {
  const char* mqttStatus = !isMqttConfigured() ? "disabled"
                           : mqttClient.connected() ? "connected"
                                                    : "disconnected";

  char buf[360];
  aquasonic::formatApiDistanceJson(
    buf, sizeof(buf), config,
    distanceFilter.isValid(), distanceFilter.value(), distanceFilter.lastRaw(),
    mqttStatus, WiFi.RSSI(), millis() / 1000UL, WiFi.localIP().toString().c_str()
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
                "{\"ok\":false,\"error\":\"Invalid numeric values.\"}");
    return;
  }

  const char* errMsg = nullptr;
  if (!aquasonic::isValidConfigValues(minDist, maxDist, capLiters, &errMsg)) {
    char errBuf[160];
    snprintf(errBuf, sizeof(errBuf), "{\"ok\":false,\"error\":\"%s\"}", errMsg);
    server.send(400, "application/json; charset=utf-8", errBuf);
    return;
  }

  config.minDistCm = minDist;
  config.maxDistCm = maxDist;
  config.capacityLiters = capLiters;
  saveConfig();

  Serial.print("New calibration saved: 100%=");
  Serial.print(config.minDistCm, 1);
  Serial.print(" cm | 0%=");
  Serial.print(config.maxDistCm, 1);
  Serial.print(" cm | capacity=");
  Serial.print(config.capacityLiters, 0);
  Serial.println(" L");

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
      server.send(404, "text/plain; charset=utf-8", "Not found");
    });

    server.begin();
    serverStarted = true;
    Serial.println("Web server started on port 80");
  }

  mdnsStarted = MDNS.begin(HOSTNAME);
  if (mdnsStarted) {
    MDNS.addService("http", "tcp", 80);
    Serial.print("Web UI: http://");
    Serial.print(HOSTNAME);
    Serial.print(".local  or  http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.print("Web UI: http://");
    Serial.println(WiFi.localIP());
  }
}

void connectToWifi() {
  if (strcmp(WIFI_SSID, "YOUR_WIFI_SSID") == 0) {
    Serial.println("Wi-Fi: please configure your credentials in include/secrets.h first.");
    return;
  }

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.hostname(HOSTNAME);

  Serial.print("Wi-Fi: connecting to ");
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
    Serial.print("Wi-Fi connected! IP: ");
    Serial.print(WiFi.localIP());
    Serial.print(" | RSSI: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
    startNetworkServices();
  } else {
    wifiWasConnected = false;
    Serial.println("Wi-Fi: connection timed out. Continuing local measurements.");
  }
}

void logWifiStatusChange() {
  bool isConnected = (WiFi.status() == WL_CONNECTED);
  if (isConnected == wifiWasConnected) {
    return;
  }

  wifiWasConnected = isConnected;
  if (isConnected) {
    Serial.print("Wi-Fi reconnected! IP: ");
    Serial.print(WiFi.localIP());
    Serial.print(" | RSSI: ");
    Serial.print(WiFi.RSSI());
    Serial.println(" dBm");
    startNetworkServices();
  } else {
    Serial.println("Wi-Fi connection lost. Reconnecting automatically...");
  }
}

void measureDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG_PIN, LOW);

  unsigned long durationUs = pulseIn(ECHO_PIN, HIGH, PULSE_TIMEOUT_US);

  if (durationUs == 0) {
    distanceFilter.recordMiss();
    Serial.println("No echo (too close <20 cm, out of range, or check wiring)");
    return;
  }

  float rawCm = durationUs * CM_PER_US;
  distanceFilter.addSample(rawCm);

  float pct = aquasonic::calculateFillPercent(
    distanceFilter.value(), config.minDistCm, config.maxDistCm
  );
  Serial.print("Distance: ");
  Serial.print(distanceFilter.value(), 1);
  Serial.print(" cm (raw ");
  Serial.print(distanceFilter.lastRaw(), 1);
  Serial.print(" cm) | Fill level: ");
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
  Serial.println("AquaSonic - Cistern Level Monitor");
  Serial.println("TRIG: D5 (GPIO14) | ECHO: D6 (GPIO12)");
  Serial.print("Device ID: aquasonic_");
  Serial.println(chipIdHex);
  Serial.println("Note: minimum reliable distance is ~20 cm");
  Serial.println("========================================");

  loadConfig();

  if (isMqttConfigured()) {
    mqttClient.setServer(MQTT_HOST, MQTT_PORT);
    mqttClient.setBufferSize(1024);
    mqttClient.setCallback(mqttCallback);
    Serial.print("MQTT configured: ");
    Serial.print(MQTT_HOST);
    Serial.print(":");
    Serial.println(MQTT_PORT);
  } else {
    Serial.println("MQTT: disabled (MQTT_HOST not set in include/secrets.h).");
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
