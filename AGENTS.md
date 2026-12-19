# AGENTS.md

Guidelines for coding agents working in the **AquaSonic** repository.

## Language Guidelines
- Write all source code (variables, functions, classes, types), inline comments, docstrings, commit messages, and README/documentation files in **English**.
- Respond in the chat in the language used by the user (e.g., German).

## Project Overview
AquaSonic is a cistern water-level monitor built on a **NodeMCU V3 (ESP8266)** and an **AJ-SR04M** waterproof ultrasonic sensor. It provides:
- Serial distance/fill-level output over USB (`115200` baud)
- Embedded responsive web UI with live calibration (`http://aquasonic.local`) and JSON endpoints (`/api/distance`, `/api/config`)
- Persistent calibration in EEPROM (`min_dist_cm`, `max_dist_cm`, `capacity_liters`)
- MQTT integration with **Home Assistant Auto-Discovery** (`fill_percent` and `liters` sensors, `min_dist_cm` and `max_dist_cm` number config entities, LWT availability)

## Repository Layout
- `src/main.cpp` – ESP8266 firmware glue (GPIO trigger/echo, Wi-Fi, mDNS, web server, EEPROM, MQTT)
- `include/web_ui.h` – Embedded single-page UI stored in `PROGMEM` (no external CDN dependencies)
- `include/secrets.h.example` – Template for Wi-Fi and MQTT credentials (`include/secrets.h` is git-ignored)
- `lib/aquasonic_core/` – Hardware-free C++17 core logic (config validation, fill-level/volume math, strict float parsing, median filter, JSON formatters)
- `test/test_core/test_main.cpp` – Native Unity unit tests covering `aquasonic_core`
- `scripts/enable_coverage.py` – Adds `--coverage` compile/link flags for `[env:native]` (works on macOS Clang and Linux GCC)
- `VERSION` – Single SemVer string driving automated GitHub Releases
- `.github/workflows/ci.yml` – Runs native unit tests, enforces `>= 90%` line coverage on `lib/aquasonic_core/src/`, and compile-checks `nodemcuv2`
- `.github/workflows/release.yml` – Creates a GitHub Release with `aquasonic-v<VERSION>.zip` whenever `VERSION` changes on `main`

## Hardware Constraints
- Board: LoLin NodeMCU V3 (`nodemcuv2` in PlatformIO), **2.4 GHz Wi-Fi only**
- Power: Use **`VU`** (not `VIN`) for USB 5 V output; use a voltage divider (e.g., `10 kΩ` / `20 kΩ`) on `ECHO` (`D6` / GPIO12) because ESP8266 GPIOs are not 5 V tolerant
- Pins: `TRIG` → `D5` (GPIO14), `ECHO` → `D6` (GPIO12)
- Sensor: AJ-SR04M in default trigger/echo mode (`R19` open); minimum reliable distance (blind zone) is ~20–25 cm

## Commands
On macOS with Homebrew, PlatformIO may live at `/opt/homebrew/bin/pio` if not on the default `PATH`.

```bash
# Run native unit tests (no hardware required)
pio test -e native

# Measure line coverage (requires gcovr)
gcovr --root . --filter 'lib/aquasonic_core/src/' --object-directory .pio/build/native --txt --print-summary

# Compile ESP8266 firmware (default_envs = nodemcuv2)
pio run -e nodemcuv2

# Flash and monitor over USB
pio run -t upload && pio device monitor
```

## Conventions & Safety Rules
- **Secrets:** Never commit, print, or overwrite real credentials in `include/secrets.h`. Keep `include/secrets.h.example` updated when adding new config keys.
- **Core logic separation:** Keep pure calculations, filtering, parsing, validation, and JSON formatting inside `lib/aquasonic_core/` with zero Arduino/ESP8266 headers, and cover changes with Unity tests in `test/test_core/`.
- **Non-blocking loop:** Avoid long `delay()` calls in `loop()` so `ESP8266WebServer`, `MDNS`, and `PubSubClient` stay responsive.
- **MQTT buffer:** Keep `mqttClient.setBufferSize(1024)` (or larger) because Home Assistant Auto-Discovery payloads exceed PubSubClient's 256-byte default.
- **PlatformIO defaults:** Keep `default_envs = nodemcuv2` in `[platformio]` so `pio run -t upload` targets the board directly.
- **Release bundle:** Whenever new top-level files/directories are required to build or test, update the bundle copy step in `.github/workflows/release.yml`.
- **Line coverage target:** Keep `lib/aquasonic_core/src/` at or above `90%` line coverage (enforced by CI).
