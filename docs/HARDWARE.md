# Hardware

## Placa compatible

Este firmware está probado y funcionando en:

- **KC868-A4S** (Kincony) — ESP32 clásico, **4 MB de flash**.

## Firmware

- Proyecto ESP-IDF 6.1 (`touch360_hmi`), versión `1.0.0`.
- Particiones: `ota_0` y `ota_1` de 1,75 MB, `storage` de 384 KB (logs) y
  `nvs` de 24 KB.

## Conexiones

### HMI STONE (UART2)

| Señal | GPIO |
|---|---|
| TX ESP32 → RX HMI | **14** |
| RX ESP32 ← TX HMI | **5** |
| Baudios | 115200 8N1 |

### Bus I²C

| Señal | GPIO |
|---|---|
| SDA | **4** |
| SCL | **16** |

Dispositivos:

| Dirección | Dispositivo | Uso |
|---|---|---|
| `0x24` | PCF8574 | entradas/salidas de la máquina |
| `0x40` | PCA9685 | PWM del motor (canal 7, 1000 Hz) |

Mapa del PCF8574:

| Pin | Función |
|---|---|
| P0 | relé de motor |
| P2 | electroválvula |
| P4 | sensor de papel superior |
| P5 | sensor de papel inferior |
| P6 | sensor de vueltas (flanco de subida) |
| P7 | sensor de test |

### Otros GPIO

| GPIO | Uso |
|---|---|
| 25, 26, 27 | salidas a 0 (como en la máquina original) |

## Red

- AP de configuración: **`Bobinadora-0001`** / **`20120415H`** en
  `192.168.4.1`.
- Con credenciales guardadas se conecta como STA; la web queda en la IP
  asignada y se muestra en `lbDebug` de Home.
- Web: configuración WiFi, OTA desde GitHub, estado y logs.

## Notas

- La lógica de los sensores de papel está **invertida temporalmente** porque
  no hay sensores conectados. Debe revertirse en `main/src/Motor.cpp` al
  instalarlos.
- Esta placa no usa los relés/entradas integrados del KC868-A4S: el control se
  hace con el PCF8574 y el PCA9685 externos, igual que el diseño original de
  la máquina.
