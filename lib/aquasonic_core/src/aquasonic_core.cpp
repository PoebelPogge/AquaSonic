#include "aquasonic_core.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace aquasonic {

Config makeDefaultConfig() {
  Config cfg{};
  cfg.magic = CONFIG_MAGIC;
  cfg.minDistCm = DEFAULT_MIN_DIST_CM;
  cfg.maxDistCm = DEFAULT_MAX_DIST_CM;
  cfg.capacityLiters = DEFAULT_CAPACITY_L;
  return cfg;
}

bool isValidConfigValues(float minDistCm, float maxDistCm, float capacityLiters,
                         const char** errorMsg) {
  if (!std::isfinite(minDistCm) || !std::isfinite(maxDistCm) ||
      !std::isfinite(capacityLiters)) {
    if (errorMsg) *errorMsg = "Ungueltige Zahlenwerte.";
    return false;
  }

  if (minDistCm < MIN_DIST_CM_LIMIT || maxDistCm > MAX_DIST_CM_LIMIT) {
    if (errorMsg) {
      *errorMsg = "Distanzen muessen zwischen 0 und 600 cm liegen.";
    }
    return false;
  }

  if (maxDistCm <= minDistCm + MIN_SPAN_CM) {
    if (errorMsg) {
      *errorMsg = "Maximaldistanz muss groesser als Minimaldistanz (+1 cm) sein.";
    }
    return false;
  }

  if (capacityLiters < 0.0f || capacityLiters > MAX_CAPACITY_L) {
    if (errorMsg) {
      *errorMsg = "Nutzvolumen muss zwischen 0 und 1000000 L liegen.";
    }
    return false;
  }

  if (errorMsg) *errorMsg = nullptr;
  return true;
}

bool isStoredConfigValid(const Config& cfg) {
  if (cfg.magic != CONFIG_MAGIC) {
    return false;
  }
  return isValidConfigValues(cfg.minDistCm, cfg.maxDistCm, cfg.capacityLiters);
}

float calculateFillPercent(float distCm, float minDistCm, float maxDistCm) {
  float span = maxDistCm - minDistCm;
  if (!std::isfinite(distCm) || !std::isfinite(span) || span <= 0.0f) {
    return 0.0f;
  }
  float pct = ((maxDistCm - distCm) / span) * 100.0f;
  if (pct < 0.0f) return 0.0f;
  if (pct > 100.0f) return 100.0f;
  return pct;
}

float calculateLiters(float fillPercent, float capacityLiters) {
  if (!std::isfinite(fillPercent) || !std::isfinite(capacityLiters) ||
      capacityLiters <= 0.0f) {
    return 0.0f;
  }
  float pct = fillPercent;
  if (pct < 0.0f) pct = 0.0f;
  if (pct > 100.0f) pct = 100.0f;
  return (pct / 100.0f) * capacityLiters;
}

bool parseFloatStrict(const char* raw, float& out) {
  if (!raw) {
    return false;
  }

  // Fuehrende Leerzeichen ueberspringen
  while (*raw != '\0' && std::isspace(static_cast<unsigned char>(*raw))) {
    ++raw;
  }

  size_t len = std::strlen(raw);
  // Abschliessende Leerzeichen abschneiden
  while (len > 0 && std::isspace(static_cast<unsigned char>(raw[len - 1]))) {
    --len;
  }

  if (len == 0 || len >= 64) {
    return false;
  }

  char tmp[64];
  for (size_t i = 0; i < len; ++i) {
    tmp[i] = (raw[i] == ',') ? '.' : raw[i];
  }
  tmp[len] = '\0';

  char* endPtr = nullptr;
  float val = std::strtof(tmp, &endPtr);
  if (endPtr == tmp || *endPtr != '\0' || !std::isfinite(val)) {
    return false;
  }

  out = val;
  return true;
}

MedianFilter::MedianFilter()
    : buf_{}, count_(0), idx_(0), consecutiveMisses_(0), valid_(false),
      median_(0.0f), lastRaw_(0.0f) {}

void MedianFilter::reset() {
  count_ = 0;
  idx_ = 0;
  consecutiveMisses_ = 0;
  valid_ = false;
  median_ = 0.0f;
  lastRaw_ = 0.0f;
}

bool MedianFilter::addSample(float value) {
  if (!std::isfinite(value)) {
    return recordMiss();
  }

  consecutiveMisses_ = 0;
  lastRaw_ = value;
  buf_[idx_] = value;
  idx_ = (idx_ + 1) % MEDIAN_WINDOW;
  if (count_ < MEDIAN_WINDOW) {
    ++count_;
  }

  median_ = computeMedian();
  valid_ = true;
  return true;
}

bool MedianFilter::recordMiss() {
  if (consecutiveMisses_ < 255) {
    ++consecutiveMisses_;
  }
  if (consecutiveMisses_ >= MAX_CONSECUTIVE_MISSES) {
    count_ = 0;
    idx_ = 0;
    valid_ = false;
    median_ = 0.0f;
  }
  return valid_;
}

float MedianFilter::computeMedian() const {
  if (count_ == 0) {
    return 0.0f;
  }
  float sorted[MEDIAN_WINDOW];
  for (size_t i = 0; i < count_; ++i) {
    sorted[i] = buf_[i];
  }
  for (size_t i = 1; i < count_; ++i) {
    float key = sorted[i];
    size_t j = i;
    while (j > 0 && sorted[j - 1] > key) {
      sorted[j] = sorted[j - 1];
      --j;
    }
    sorted[j] = key;
  }
  size_t mid = count_ / 2;
  if (count_ % 2 == 1) {
    return sorted[mid];
  }
  return (sorted[mid - 1] + sorted[mid]) / 2.0f;
}

static bool writeNullableValues(const Config& cfg, bool valid, float distanceCm,
                                float rawDistanceCm, char* distBuf,
                                size_t distSize, char* rawBuf, size_t rawSize,
                                char* pctBuf, size_t pctSize, char* litersBuf,
                                size_t litersSize) {
  if (valid) {
    float pct = calculateFillPercent(distanceCm, cfg.minDistCm, cfg.maxDistCm);
    std::snprintf(distBuf, distSize, "%.1f", distanceCm);
    if (rawBuf && rawSize > 0) {
      std::snprintf(rawBuf, rawSize, "%.1f", rawDistanceCm);
    }
    std::snprintf(pctBuf, pctSize, "%.1f", pct);
    if (cfg.capacityLiters > 0.0f) {
      std::snprintf(litersBuf, litersSize, "%.1f",
                    calculateLiters(pct, cfg.capacityLiters));
    } else {
      std::snprintf(litersBuf, litersSize, "null");
    }
  } else {
    std::snprintf(distBuf, distSize, "null");
    if (rawBuf && rawSize > 0) {
      std::snprintf(rawBuf, rawSize, "null");
    }
    std::snprintf(pctBuf, pctSize, "null");
    std::snprintf(litersBuf, litersSize, "null");
  }
  return true;
}

bool formatConfigJson(char* buf, size_t bufSize, const Config& cfg,
                      bool includeOk) {
  if (!buf || bufSize == 0) {
    return false;
  }
  int n = 0;
  if (includeOk) {
    n = std::snprintf(
        buf, bufSize,
        "{\"ok\":true,\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f}",
        cfg.minDistCm, cfg.maxDistCm, cfg.capacityLiters);
  } else {
    n = std::snprintf(
        buf, bufSize,
        "{\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f}",
        cfg.minDistCm, cfg.maxDistCm, cfg.capacityLiters);
  }
  return n > 0 && static_cast<size_t>(n) < bufSize;
}

bool formatMqttStateJson(char* buf, size_t bufSize, const Config& cfg,
                         bool valid, float distanceCm) {
  if (!buf || bufSize == 0) {
    return false;
  }
  char distBuf[16];
  char pctBuf[16];
  char litersBuf[16];
  writeNullableValues(cfg, valid, distanceCm, distanceCm,
                      distBuf, sizeof(distBuf), nullptr, 0,
                      pctBuf, sizeof(pctBuf), litersBuf, sizeof(litersBuf));

  int n = std::snprintf(
      buf, bufSize,
      "{\"fill_percent\":%s,\"liters\":%s,\"distance_cm\":%s,"
      "\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f,\"valid\":%s}",
      pctBuf, litersBuf, distBuf, cfg.minDistCm, cfg.maxDistCm,
      cfg.capacityLiters, valid ? "true" : "false");
  return n > 0 && static_cast<size_t>(n) < bufSize;
}

bool formatApiDistanceJson(char* buf, size_t bufSize, const Config& cfg,
                           bool valid, float distanceCm, float rawDistanceCm,
                           const char* mqttStatus, int rssi,
                           unsigned long uptimeS, const char* ip) {
  if (!buf || bufSize == 0) {
    return false;
  }
  char distBuf[16];
  char rawBuf[16];
  char pctBuf[16];
  char litersBuf[16];
  writeNullableValues(cfg, valid, distanceCm, rawDistanceCm,
                      distBuf, sizeof(distBuf), rawBuf, sizeof(rawBuf),
                      pctBuf, sizeof(pctBuf), litersBuf, sizeof(litersBuf));

  int n = std::snprintf(
      buf, bufSize,
      "{\"distance_cm\":%s,\"raw_distance_cm\":%s,\"fill_percent\":%s,\"liters\":%s,"
      "\"valid\":%s,\"min_dist_cm\":%.1f,\"max_dist_cm\":%.1f,\"capacity_liters\":%.0f,"
      "\"mqtt\":\"%s\",\"rssi\":%d,\"uptime_s\":%lu,\"ip\":\"%s\"}",
      distBuf, rawBuf, pctBuf, litersBuf, valid ? "true" : "false",
      cfg.minDistCm, cfg.maxDistCm, cfg.capacityLiters,
      mqttStatus ? mqttStatus : "disabled", rssi, uptimeS, ip ? ip : "");
  return n > 0 && static_cast<size_t>(n) < bufSize;
}

}  // namespace aquasonic
