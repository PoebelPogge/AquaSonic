# AquaSonic – NodeMCU V3 + AJ-SR04M

Cistern water-level monitor built on a **NodeMCU V3 (ESP8266)** and an **AJ-SR04M** waterproof ultrasonic sensor (default trigger/echo mode, `R19` open). Provides USB serial output, a responsive embedded web UI with live calibration, and Home Assistant MQTT Auto-Discovery.

## Wiring

| AJ-SR04M | NodeMCU V3 | Note |
| :--- | :--- | :--- |
| `5V` | `VU` | 5 V directly from USB *(alternatively `3V` for a quick test without resistors)* |
| `GND` | `G` | Common ground |
| `TRIG` / `RX` | `D5` (GPIO14) | Connect directly |
| `ECHO` / `TX` | `D6` (GPIO12) | **Use a voltage divider when powered from `VU` (5 V)!** |

> **Important:** On the NodeMCU V3 (LoLin), **`VU`** (not `VIN`) outputs 5 V from the USB port.

### Voltage divider for `ECHO` (when powered from 5 V on `VU`)

```text
ECHO (5V) ──[ 10 kΩ ]──┬──> D6 / GPIO12 (~3.3 V)
                       │
                    [ 20 kΩ ]
                       │
                      GND
```

*(Alternatively `1 kΩ` and `2 kΩ` work the same way.)*

## Wi-Fi setup (`secrets.h`)

Credentials live in `include/secrets.h` (git-ignored so they are never committed). Use `include/secrets.h.example` as a template.

1. Copy `include/secrets.h.example` to `include/secrets.h` and set `WIFI_SSID` and `WIFI_PASSWORD`.
2. Note: The ESP8266 supports **2.4 GHz Wi-Fi only** (no 5 GHz).

After boot, the serial monitor prints the assigned IP address, signal strength (`RSSI`), and web UI URL.

## Home Assistant (MQTT Auto-Discovery)

AquaSonic supports **MQTT Auto-Discovery** and automatically appears as a single device (`AquaSonic`) under **Settings → Devices & Services → MQTT** — no YAML required.

1. Set your MQTT broker details in `include/secrets.h` (`MQTT_HOST`, `MQTT_PORT`, optional `MQTT_USER` / `MQTT_PASSWORD`). Leaving `MQTT_HOST` empty or set to `YOUR_MQTT_BROKER` disables MQTT.
2. Flash the firmware — the ESP connects automatically and creates these entities:

| Type | Name | Description |
| :--- | :--- | :--- |
| Sensor | **Fill Level** | Fill level in `%` (`state_class: measurement`) |
| Sensor | **Volume** | Volume in `L` (`device_class: volume_storage`, active when capacity > 0) |
| Number | **Min Distance (100%)** | Sets `min_dist_cm` from HA (persisted in EEPROM & synced with web UI) |
| Number | **Max Distance (0%)** | Sets `max_dist_cm` from HA (persisted in EEPROM & synced with web UI) |

### MQTT topics

- `aquasonic/availability` – `online` / `offline` (LWT, retained)
- `aquasonic/state` – JSON state every `10 s` and immediately after config changes
- `aquasonic/number/min_dist/state` & `.../set` – minimum distance (100% full)
- `aquasonic/number/max_dist/state` & `.../set` – maximum distance (0% empty)

## Web UI & API

Once connected to Wi-Fi, open the live dashboard in your browser:

- **`http://aquasonic.local`** *(via mDNS / Bonjour)*
- or directly via the IP address printed on serial (e.g., `http://192.168.1.42`)

The UI displays:

- **Cistern fill level in `%`** (with an animated tank gauge),
- optional **volume in liters** (when capacity > 0 is configured),
- filtered **distance in `cm`/`m`** (5-sample median filter to reject outliers),
- **live history chart** of the last 40 fill-level readings,
- **in-browser calibration** (`min_dist_cm` = 100% full, `max_dist_cm` = 0% empty, optional `capacity_liters`) with *Current* buttons and persistent `EEPROM` storage,
- Wi-Fi signal strength, uptime, IP address, and MQTT status.

Updates run every second with zero external CDN dependencies.

Two JSON endpoints are available:

- **`GET /api/distance`** – current readings, fill level, and active calibration:
  ```json
  {"distance_cm":80.5,"raw_distance_cm":80.2,"fill_percent":74.8,"liters":null,"valid":true,"min_dist_cm":30.0,"max_dist_cm":230.0,"capacity_liters":0,"mqtt":"connected","rssi":-58,"uptime_s":123,"ip":"192.168.1.42"}
  ```
- **`GET /api/config`** / **`POST /api/config`** – read or update calibration values (`min_dist_cm`, `max_dist_cm`, `capacity_liters` as form data).

## Flashing & serial monitor (PlatformIO)

1. **Install PlatformIO CLI** (one-time):
   ```bash
   brew install platformio
   ```
   *(Or install the PlatformIO extension in VS Code.)*

2. **Connect the NodeMCU V3 via a USB data cable** and run:
   ```bash
   pio run -t upload
   ```

3. **View serial output in the terminal:**
   ```bash
   pio device monitor
   ```
   *(Exit with `Ctrl + C`.)*

Alternatively, use macOS built-in `screen`:
```bash
ls /dev/cu.*
screen /dev/cu.wchusbserialXXXX 115200
```
*(Exit with `Ctrl + A`, then `K`, then `Y`.)*

## Tests & coverage

Pure core logic (fill level, volume, median filter, float parsing, config validation, JSON formatting) lives in `lib/aquasonic_core/` with zero hardware dependencies and runs natively via **Unity**:

```bash
pio test -e native
```

### Generate coverage locally (`gcovr`)

```bash
brew install gcovr
gcovr --root . --filter 'lib/aquasonic_core/src/' --object-directory .pio/build/native --txt --print-summary
```

For a detailed HTML report:

```bash
gcovr --root . --filter 'lib/aquasonic_core/src/' --object-directory .pio/build/native --html-details coverage.html
```

## Troubleshooting

- **No serial port found:** Try a different Micro-USB cable (data cable vs. charge-only) or install the CH340 driver if needed.
- **Always showing "No echo":** The AJ-SR04M has a blind zone of roughly **20 cm**. Keep at least 25–30 cm distance when testing.
- **`R19` resistor populated:** If a resistor is soldered onto the `R19` pads of the sensor board, the module operates in a UART or low-power mode instead of trigger/echo mode.
