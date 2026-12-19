#include <unity.h>

#include <cmath>
#include <cstring>

#include "aquasonic_core.h"

using namespace aquasonic;

void setUp() {}
void tearDown() {}

void test_default_config_is_valid() {
  Config cfg = makeDefaultConfig();
  TEST_ASSERT_EQUAL_UINT32(CONFIG_MAGIC, cfg.magic);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 30.0f, cfg.minDistCm);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 230.0f, cfg.maxDistCm);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, cfg.capacityLiters);
  TEST_ASSERT_TRUE(isStoredConfigValid(cfg));
}

void test_stored_config_rejects_bad_magic() {
  Config cfg = makeDefaultConfig();
  cfg.magic = 0xDEADBEEFUL;
  TEST_ASSERT_FALSE(isStoredConfigValid(cfg));
}

void test_validate_config_boundaries() {
  const char* err = nullptr;

  TEST_ASSERT_TRUE(isValidConfigValues(0.0f, 600.0f, 0.0f, &err));
  TEST_ASSERT_NULL(err);
  TEST_ASSERT_TRUE(isValidConfigValues(25.0f, 26.1f, 1000000.0f, &err));

  // NaN / Inf
  TEST_ASSERT_FALSE(isValidConfigValues(NAN, 100.0f, 0.0f, &err));
  TEST_ASSERT_NOT_NULL(err);
  TEST_ASSERT_FALSE(isValidConfigValues(10.0f, INFINITY, 0.0f, &err));
  TEST_ASSERT_FALSE(isValidConfigValues(10.0f, 100.0f, NAN, &err));

  // Distanzgrenzen
  TEST_ASSERT_FALSE(isValidConfigValues(-1.0f, 100.0f, 0.0f, &err));
  TEST_ASSERT_FALSE(isValidConfigValues(10.0f, 601.0f, 0.0f, &err));

  // Mindestabstand zwischen min und max
  TEST_ASSERT_FALSE(isValidConfigValues(100.0f, 100.0f, 0.0f, &err));
  TEST_ASSERT_FALSE(isValidConfigValues(100.0f, 101.0f, 0.0f, &err));
  TEST_ASSERT_FALSE(isValidConfigValues(120.0f, 100.0f, 0.0f, &err));

  // Volumen
  TEST_ASSERT_FALSE(isValidConfigValues(30.0f, 230.0f, -10.0f, &err));
  TEST_ASSERT_FALSE(isValidConfigValues(30.0f, 230.0f, 1000001.0f, &err));
}

void test_calculate_fill_percent() {
  // Normalbereich
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, calculateFillPercent(30.0f, 30.0f, 230.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, calculateFillPercent(230.0f, 30.0f, 230.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 75.0f, calculateFillPercent(80.0f, 30.0f, 230.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 50.0f, calculateFillPercent(130.0f, 30.0f, 230.0f));

  // Clamping bei Ueberlauf / unter leer
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, calculateFillPercent(10.0f, 30.0f, 230.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, calculateFillPercent(300.0f, 30.0f, 230.0f));

  // Ungueltige Spanne oder NaN
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, calculateFillPercent(50.0f, 100.0f, 100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, calculateFillPercent(50.0f, 200.0f, 100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, calculateFillPercent(NAN, 30.0f, 230.0f));
}

void test_calculate_liters() {
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 3750.0f, calculateLiters(75.0f, 5000.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calculateLiters(75.0f, 0.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calculateLiters(75.0f, -100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calculateLiters(-10.0f, 5000.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 5000.0f, calculateLiters(120.0f, 5000.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 0.0f, calculateLiters(NAN, 5000.0f));
}

void test_parse_float_strict_valid() {
  float out = 0.0f;

  TEST_ASSERT_TRUE(parseFloatStrict("30.5", out));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 30.5f, out);

  TEST_ASSERT_TRUE(parseFloatStrict("  42,75  \n", out));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 42.75f, out);

  TEST_ASSERT_TRUE(parseFloatStrict("0", out));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, out);

  TEST_ASSERT_TRUE(parseFloatStrict("-5.2", out));
  TEST_ASSERT_FLOAT_WITHIN(0.001f, -5.2f, out);
}

void test_parse_float_strict_invalid() {
  float out = 99.0f;

  TEST_ASSERT_FALSE(parseFloatStrict(nullptr, out));
  TEST_ASSERT_FALSE(parseFloatStrict("", out));
  TEST_ASSERT_FALSE(parseFloatStrict("   \t  ", out));
  TEST_ASSERT_FALSE(parseFloatStrict("abc", out));
  TEST_ASSERT_FALSE(parseFloatStrict("12.3cm", out));
  TEST_ASSERT_FALSE(parseFloatStrict("12.3.4", out));
  TEST_ASSERT_FALSE(parseFloatStrict("30,5,1", out));
  TEST_ASSERT_FALSE(parseFloatStrict("nan", out));
  TEST_ASSERT_FALSE(parseFloatStrict("inf", out));
  TEST_ASSERT_FALSE(parseFloatStrict("-inf", out));
  TEST_ASSERT_FALSE(parseFloatStrict("12345678901234567890123456789012345678901234567890123456789012345", out));
}

void test_median_filter_rejects_outliers() {
  MedianFilter f;
  TEST_ASSERT_FALSE(f.isValid());
  TEST_ASSERT_EQUAL_UINT(0, f.count());

  TEST_ASSERT_TRUE(f.addSample(100.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, f.value());

  TEST_ASSERT_TRUE(f.addSample(102.0f));
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 101.0f, f.value());  // gerade Anzahl -> Mittelwert

  TEST_ASSERT_TRUE(f.addSample(400.0f));  // Ausreisser!
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 102.0f, f.value());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 400.0f, f.lastRaw());

  TEST_ASSERT_TRUE(f.addSample(101.0f));
  TEST_ASSERT_TRUE(f.addSample(99.0f));
  TEST_ASSERT_EQUAL_UINT(5, f.count());
  // Sortiert: 99, 100, 101, 102, 400 -> Median = 101
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 101.0f, f.value());

  // Ringpuffer rollt weiter und schiebt 100 heraus
  TEST_ASSERT_TRUE(f.addSample(100.5f));
  TEST_ASSERT_EQUAL_UINT(5, f.count());
  // Sortiert: 99, 100.5, 101, 102, 400 -> Median = 101
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 101.0f, f.value());
}

void test_median_filter_misses_and_reset() {
  MedianFilter f;
  f.addSample(80.0f);
  f.addSample(82.0f);

  // 1. und 2. Fehlversuch behalten letzten gueltigen Wert
  TEST_ASSERT_TRUE(f.recordMiss());
  TEST_ASSERT_EQUAL_UINT8(1, f.consecutiveMisses());
  TEST_ASSERT_TRUE(f.recordMiss());
  TEST_ASSERT_EQUAL_UINT8(2, f.consecutiveMisses());
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 81.0f, f.value());

  // 3. Fehlversuch invalidiert und leert den Puffer
  TEST_ASSERT_FALSE(f.recordMiss());
  TEST_ASSERT_FALSE(f.isValid());
  TEST_ASSERT_EQUAL_UINT(0, f.count());

  // NaN zaehlt wie ein Miss
  f.addSample(50.0f);
  TEST_ASSERT_TRUE(f.addSample(NAN));
  TEST_ASSERT_EQUAL_UINT8(1, f.consecutiveMisses());

  f.reset();
  TEST_ASSERT_FALSE(f.isValid());
  TEST_ASSERT_EQUAL_UINT(0, f.count());
  TEST_ASSERT_EQUAL_UINT8(0, f.consecutiveMisses());
}

void test_format_config_json() {
  Config cfg = {CONFIG_MAGIC, 30.0f, 230.0f, 5000.0f};
  char buf[192];

  TEST_ASSERT_TRUE(formatConfigJson(buf, sizeof(buf), cfg, false));
  TEST_ASSERT_EQUAL_STRING(
      "{\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":5000}",
      buf);

  TEST_ASSERT_TRUE(formatConfigJson(buf, sizeof(buf), cfg, true));
  TEST_ASSERT_EQUAL_STRING(
      "{\"ok\":true,\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":5000}",
      buf);

  // Zu kleiner Puffer wird sauber erkannt
  TEST_ASSERT_FALSE(formatConfigJson(buf, 10, cfg, false));
  TEST_ASSERT_FALSE(formatConfigJson(nullptr, sizeof(buf), cfg, false));
}

void test_format_mqtt_state_json() {
  Config cfg = {CONFIG_MAGIC, 30.0f, 230.0f, 5000.0f};
  char buf[256];

  TEST_ASSERT_TRUE(formatMqttStateJson(buf, sizeof(buf), cfg, true, 80.0f));
  TEST_ASSERT_EQUAL_STRING(
      "{\"fill_percent\":75.0,\"liters\":3750.0,\"distance_cm\":80.0,"
      "\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":5000,\"valid\":true}",
      buf);

  cfg.capacityLiters = 0.0f;
  TEST_ASSERT_TRUE(formatMqttStateJson(buf, sizeof(buf), cfg, true, 80.0f));
  TEST_ASSERT_EQUAL_STRING(
      "{\"fill_percent\":75.0,\"liters\":null,\"distance_cm\":80.0,"
      "\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":0,\"valid\":true}",
      buf);

  TEST_ASSERT_TRUE(formatMqttStateJson(buf, sizeof(buf), cfg, false, 0.0f));
  TEST_ASSERT_EQUAL_STRING(
      "{\"fill_percent\":null,\"liters\":null,\"distance_cm\":null,"
      "\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":0,\"valid\":false}",
      buf);

  TEST_ASSERT_FALSE(formatMqttStateJson(nullptr, sizeof(buf), cfg, true, 80.0f));
  TEST_ASSERT_FALSE(formatMqttStateJson(buf, 12, cfg, true, 80.0f));
}

void test_format_api_distance_json() {
  Config cfg = {CONFIG_MAGIC, 30.0f, 230.0f, 4000.0f};
  char buf[360];

  TEST_ASSERT_TRUE(formatApiDistanceJson(buf, sizeof(buf), cfg, true, 80.0f, 81.5f,
                                         "connected", -62, 120UL, "192.168.1.42"));
  TEST_ASSERT_EQUAL_STRING(
      "{\"distance_cm\":80.0,\"raw_distance_cm\":81.5,\"fill_percent\":75.0,\"liters\":3000.0,"
      "\"valid\":true,\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":4000,"
      "\"mqtt\":\"connected\",\"rssi\":-62,\"uptime_s\":120,\"ip\":\"192.168.1.42\"}",
      buf);

  TEST_ASSERT_TRUE(formatApiDistanceJson(buf, sizeof(buf), cfg, false, 0.0f, 0.0f,
                                         nullptr, -70, 5UL, nullptr));
  TEST_ASSERT_EQUAL_STRING(
      "{\"distance_cm\":null,\"raw_distance_cm\":null,\"fill_percent\":null,\"liters\":null,"
      "\"valid\":false,\"min_dist_cm\":30.0,\"max_dist_cm\":230.0,\"capacity_liters\":4000,"
      "\"mqtt\":\"disabled\",\"rssi\":-70,\"uptime_s\":5,\"ip\":\"\"}",
      buf);

  TEST_ASSERT_FALSE(formatApiDistanceJson(nullptr, sizeof(buf), cfg, false, 0.0f, 0.0f,
                                          "disabled", -70, 0UL, ""));
  TEST_ASSERT_FALSE(formatApiDistanceJson(buf, 16, cfg, true, 80.0f, 81.5f,
                                          "connected", -62, 120UL, "192.168.1.42"));
}

int main(int argc, char** argv) {
  (void)argc;
  (void)argv;
  UNITY_BEGIN();
  RUN_TEST(test_default_config_is_valid);
  RUN_TEST(test_stored_config_rejects_bad_magic);
  RUN_TEST(test_validate_config_boundaries);
  RUN_TEST(test_calculate_fill_percent);
  RUN_TEST(test_calculate_liters);
  RUN_TEST(test_parse_float_strict_valid);
  RUN_TEST(test_parse_float_strict_invalid);
  RUN_TEST(test_median_filter_rejects_outliers);
  RUN_TEST(test_median_filter_misses_and_reset);
  RUN_TEST(test_format_config_json);
  RUN_TEST(test_format_mqtt_state_json);
  RUN_TEST(test_format_api_distance_json);
  return UNITY_END();
}
