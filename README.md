# AquaSonic – NodeMCU V3 + AJ-SR04M

Minimaler Test-Sketch zum Messen von Distanzen mit einem **NodeMCU V3 (ESP8266)** und einem **AJ-SR04M** Ultraschallsensor (Standard-Modus, Lötplatz `R19` offen). Ausgabe erfolgt per USB direkt im Terminal.

## Verkabelung

| AJ-SR04M | NodeMCU V3 | Hinweis |
| :--- | :--- | :--- |
| `5V` | `VU` | 5 V direkt vom USB *(alternativ `3V` für Schnelltest ohne Widerstände)* |
| `GND` | `G` | Gemeinsame Masse |
| `TRIG` / `RX` | `D5` (GPIO14) | Direkt verbinden |
| `ECHO` / `TX` | `D6` (GPIO12) | **Bei `VU` (5 V) nur über Spannungsteiler!** |

> **Wichtig:** Auf dem NodeMCU V3 liefert **`VU`** (nicht `VIN`!) die 5 V vom USB-Anschluss.

### Spannungsteiler für `ECHO` (bei 5 V-Versorgung an `VU`)

```text
ECHO (5V) ──[ 10 kΩ ]──┬──> D6 / GPIO12 (~3,3 V)
                       │
                    [ 20 kΩ ]
                       │
                      GND
```

*(Alternativ funktionieren auch `1 kΩ` und `2 kΩ`.)*

## WLAN einrichten (`secrets.h`)

Die WLAN-Zugangsdaten liegen in `include/secrets.h` (wird von `.gitignore` ignoriert, damit sie nicht versehentlich im Git landet). Als Vorlage gibt es `include/secrets.h.example`.

1. `include/secrets.h.example` nach `include/secrets.h` kopieren und `WIFI_SSID` sowie `WIFI_PASSWORD` anpassen.
2. Hinweis: Der ESP8266 unterstützt **nur 2,4-GHz-WLAN** (kein 5 GHz).

Nach dem Start zeigt das Terminal die zugewiesene IP-Adresse, die Signalstärke (`RSSI`) sowie die URL für das Web-Interface an.

## Home Assistant (MQTT Auto-Discovery)

AquaSonic unterstützt **MQTT Auto-Discovery** und erscheint automatisch als eigenes Gerät (`AquaSonic`) unter **Einstellungen → Geräte & Dienste → MQTT** – ohne YAML in Home Assistant.

1. In `include/secrets.h` die MQTT-Zugangsdaten eintragen (`MQTT_HOST`, `MQTT_PORT`, optional `MQTT_USER` / `MQTT_PASSWORD`). Bleibt `MQTT_HOST` leer oder auf `DEIN_MQTT_BROKER`, bleibt MQTT deaktiviert.
2. Flashen – der ESP verbindet sich automatisch und legt folgende Entitäten an:

| Typ | Name | Beschreibung |
| :--- | :--- | :--- |
| Sensor | **Füllstand** | Füllstand in `%` (`state_class: measurement`) |
| Sensor | **Füllmenge** | Volumen in `L` (`device_class: volume_storage`, aktiv wenn Nutzvolumen > 0) |
| Number | **Minimaldistanz (100 %)** | Setzt `min_dist_cm` direkt aus HA (gespeichert im EEPROM & synchron mit Web-UI) |
| Number | **Maximaldistanz (0 %)** | Setzt `max_dist_cm` direkt aus HA (gespeichert im EEPROM & synchron mit Web-UI) |

### Verwendete MQTT-Topics

- `aquasonic/availability` – `online` / `offline` (LWT, retained)
- `aquasonic/state` – JSON-Status alle `10 s` sowie sofort nach Konfigurationsänderungen
- `aquasonic/number/min_dist/state` & `.../set` – Minimaldistanz (100 % voll)
- `aquasonic/number/max_dist/state` & `.../set` – Maximaldistanz (0 % leer)

## Web-Interface & API

Sobald der NodeMCU im WLAN ist, erreichst du die Live-Anzeige im Browser über:

- **`http://aquasonic.local`** *(per mDNS / Bonjour)*
- oder direkt über die IP-Adresse aus dem Terminal (z. B. `http://192.168.1.42`)

Das Interface zeigt:

- den **Zisternen-Füllstand in %** (inkl. animierter Tank-Grafik),
- optional die **Liter** (sobald ein Nutzvolumen > 0 eingetragen ist),
- die gefilterte **Distanz in `cm`/`m`** (5er-Medianfilter gegen Ausreißer),
- einen **Live-Verlauf** der letzten 40 Füllstandswerte,
- **Kalibrierung direkt im Browser** (`Minimaldistanz = 100 % voll`, `Maximaldistanz = 0 % leer`, optional `Nutzvolumen in Litern`) – mit *„Aktuell“*-Buttons zum Übernehmen des Live-Werts und dauerhafter Speicherung im Flash (`EEPROM`),
- WLAN-Signalstärke, Laufzeit und IP-Adresse.

Die Aktualisierung erfolgt jede Sekunde ohne externe CDN-Abhängigkeiten.

Zusätzlich stehen zwei JSON-Endpoints zur Verfügung:

- **`GET /api/distance`** – Messwerte + Füllstand + aktive Kalibrierung:
  ```json
  {"distance_cm":80.5,"raw_distance_cm":80.2,"fill_percent":74.8,"liters":null,"valid":true,"min_dist_cm":30.0,"max_dist_cm":230.0,"capacity_liters":0,"rssi":-58,"uptime_s":123,"ip":"192.168.1.42"}
  ```
- **`GET /api/config`** / **`POST /api/config`** – Kalibrierwerte auslesen bzw. ändern (`min_dist_cm`, `max_dist_cm`, `capacity_liters` als Form-Daten).

## Flashen & im Terminal auslesen (PlatformIO)

1. **PlatformIO CLI installieren** (einmalig, z. B. per `brew` oder `pip`):
   ```bash
   brew install platformio
   ```
   *(Oder die PlatformIO-Erweiterung in VS Code installieren.)*

2. **NodeMCU V3 per USB-Datenkabel anschließen**, dann im Projektordner ausführen:
   ```bash
   pio run -t upload
   ```

3. **Distanzwerte im Terminal anzeigen:**
   ```bash
   pio device monitor
   ```
   *(Beenden mit `Ctrl + C`.)*

Alternativ ohne PlatformIO-Monitor mit macOS-Bordmitteln:
```bash
ls /dev/cu.*
screen /dev/cu.wchusbserialXXXX 115200
```
*(Beenden mit `Ctrl + A`, dann `K`, dann `Y`.)*

## Tests & Coverage

Die reine Kernlogik (Füllstand, Liter, Median-Filter, Parsing, Validierung, JSON-Formatierung) liegt ohne Hardware-Abhängigkeiten in `lib/aquasonic_core/` und wird per **Unity** nativ auf dem Rechner getestet:

```bash
pio test -e native
```

### Coverage lokal ausgeben (`gcovr`)

```bash
brew install gcovr
gcovr --root . --filter 'lib/aquasonic_core/src/' --object-directory .pio/build/native --txt
```

Für einen detaillierten HTML-Report:

```bash
gcovr --root . --filter 'lib/aquasonic_core/src/' --object-directory .pio/build/native --html-details coverage.html
```

## Häufige Stolperfallen

- **Kein serieller Port gefunden:** Anderes Micro-USB-Kabel testen (reines Ladekabel vs. Datenkabel) oder ggf. den CH340-Treiber installieren.
- **Ständig „Kein Echo“:** Der AJ-SR04M hat einen Totbereich von ca. **20 cm**. Beim Testen mindestens 25–30 cm Abstand halten.
- **Widerstand `R19` bestückt:** Ist auf der Sensor-Platine bei `R19` ein Widerstand eingelötet, arbeitet der Sensor nicht im Trigger/Echo-Modus, sondern in einem UART- oder Low-Power-Modus.
