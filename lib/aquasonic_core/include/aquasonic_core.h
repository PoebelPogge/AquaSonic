#pragma once

#include <cstddef>
#include <cstdint>

namespace aquasonic {

constexpr uint32_t CONFIG_MAGIC = 0xA05A0001UL;
constexpr float DEFAULT_MIN_DIST_CM = 30.0f;   // 100% full
constexpr float DEFAULT_MAX_DIST_CM = 230.0f;  // 0% empty
constexpr float DEFAULT_CAPACITY_L = 0.0f;     // 0 = volume display disabled

constexpr float MIN_DIST_CM_LIMIT = 0.0f;
constexpr float MAX_DIST_CM_LIMIT = 600.0f;
constexpr float MIN_SPAN_CM = 1.0f;
constexpr float MAX_CAPACITY_L = 1000000.0f;

constexpr size_t MEDIAN_WINDOW = 5;
constexpr uint8_t MAX_CONSECUTIVE_MISSES = 3;

struct Config {
  uint32_t magic;
  float minDistCm;
  float maxDistCm;
  float capacityLiters;
};

Config makeDefaultConfig();

bool isValidConfigValues(float minDistCm, float maxDistCm, float capacityLiters,
                         const char** errorMsg = nullptr);
bool isStoredConfigValid(const Config& cfg);

float calculateFillPercent(float distCm, float minDistCm, float maxDistCm);
float calculateLiters(float fillPercent, float capacityLiters);

bool parseFloatStrict(const char* raw, float& out);

class MedianFilter {
 public:
  MedianFilter();

  void reset();
  bool addSample(float value);
  bool recordMiss();

  bool isValid() const { return valid_; }
  float value() const { return median_; }
  float lastRaw() const { return lastRaw_; }
  size_t count() const { return count_; }
  uint8_t consecutiveMisses() const { return consecutiveMisses_; }

 private:
  float computeMedian() const;

  float buf_[MEDIAN_WINDOW];
  size_t count_;
  size_t idx_;
  uint8_t consecutiveMisses_;
  bool valid_;
  float median_;
  float lastRaw_;
};

bool formatConfigJson(char* buf, size_t bufSize, const Config& cfg, bool includeOk);
bool formatMqttStateJson(char* buf, size_t bufSize, const Config& cfg,
                         bool valid, float distanceCm);
bool formatApiDistanceJson(char* buf, size_t bufSize, const Config& cfg,
                           bool valid, float distanceCm, float rawDistanceCm,
                           const char* mqttStatus, int rssi,
                           unsigned long uptimeS, const char* ip);

}  // namespace aquasonic
