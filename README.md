# Touch360-HMI

HMI y control para máquina bobinadora de papel.

## Hardware

Firmware probado y funcionando en la placa **KC868-A4S** (Kincony, ESP32,
4 MB de flash).

Conexiones, pines y periféricos: ver [`docs/HARDWARE.md`](docs/HARDWARE.md).

## Firmware

- ESP-IDF 6.1, dos slots OTA + partición de logs.
- HMI STONE por UART2 (TX GPIO14, RX GPIO5).
- WiFi AP/STA con página web de configuración, OTA desde GitHub y visor de
  logs.

## Compilar

```powershell
. .\scripts\activate-idf61.ps1
idf.py build
idf.py -p COM6 flash
```
