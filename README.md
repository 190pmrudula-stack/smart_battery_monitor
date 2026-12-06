# Smart Battery Monitor (ESP32 · Firebase · KiCad)

Megamp Industries internship hardware task. The device reads a 12 V battery's voltage and temperature, shows its status on LEDs and a buzzer, and sends readings to a Firebase Realtime Database. It also includes a 2-layer PCB designed in KiCad.

| | Link |
|---|---|
| Live simulation (Wokwi) | https://wokwi.com/projects/482671952794828801 |

## Status rules

Readings are taken every 2 s. The rules are checked in this order:

| Condition | Status | Output |
|---|---|---|
| Temperature > 45 °C | OVERHEAT | Red LED + buzzer |
| Voltage < 11.8 V | CRITICAL | Red LED |
| 11.8 V ≤ Voltage < 12.4 V | LOW | Yellow LED |
| Voltage ≥ 12.4 V | GOOD | Green LED |

Serial output (115200 baud): `V=12.45,T=31.2,STATE=GOOD`

## Pin map (ESP32 DevKit V1)

| Part | GPIO |
|---|---|
| Potentiometer (battery) | 34 |
| DHT22 | 15 |
| Green / Yellow / Red LED (220 Ω) | 25 / 26 / 27 |
| Buzzer | 13 |

## Firebase

Every 10 s the latest reading replaces `/devices/<ROLLNO>/latest` and is added to `/devices/<ROLLNO>/history`. Uploads run in their own FreeRTOS task, so a slow or dropped Wi-Fi link never delays the LEDs or the Serial output. The export is in `rtdb.json`: 11 readings, including GOOD, LOW and CRITICAL.

## PCB

- 2 layers, 48 × 48 mm, designed with Megamp's design-rules file
- DRC: **0 violations, 0 unconnected pads** (`pcb/drc.rpt`)
- Voltage divider: R1 = 100 kΩ, R2 = 22 kΩ, so 15 V becomes 2.70 V at the ADC (below 3.3 V). The full calculation is in `notes.txt`.

![Schematic](images/schematic_zommed.png)

![PCB layout](images/pcb_zommed_in.png)

![PCB layout_3d](images/pcb_3d.png)

## Files

| File | Contents |
|---|---|
| `sketch.ino` | ESP32 firmware |
| `diagram.json`, `libraries.txt` | Wokwi circuit and library list |
| `wokwi-link.txt` | Public Wokwi link |
| `rtdb.json` | Firebase Realtime Database export |
| `pcb/` | KiCad project, schematic, PCB, design rules, `drc.rpt` |
| `gerbers.zip` | Gerber and drill files for manufacturing |
| `notes.txt` | R1/R2 calculation, improvements, AI tools used |
