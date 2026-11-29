# Prueba CAN / CANopen — RAIDI-8 ↔ ENV-SENS

Proyectos aislados (no forman parte del build de Touch360).

## Hardware

| Placa | TWAI_TX | TWAI_RX | Transceptor |
|---|---|---|---|
| RAIDI-8 (ESP32-S3) | GPIO18 | GPIO17 | TJA1050 @ 3.3 V |
| ENV-SENS (ESP32-S3) | GPIO43 | GPIO44 | TJA1050 @ 3.3 V |

```text
RAIDI-8                                   ENV-SENS
GPIO18 ── TXD ┐                         ┌ TXD ── GPIO43
GPIO17 ── RXD ┤  TJA1050      CANH       TJA1050  ├ RXD ── GPIO44
              │  CANH ──────────────────── CANH    │
              │  CANL ──────────────────── CANL    │
              └ 120Ω                      120Ω    ┘
```

- Bitrate: **250 kbps**.
- **120 Ω en cada extremo** (no en los nodos intermedios).
- **GND común** entre placas.
- `S` del TJA1050 a GND (modo normal).
- Si no hay tramas, intercambiar TX/RX (17↔18, 43↔44).

### Aviso ENV-SENS

GPIO43/44 son UART0. Al usarlas como TWAI **se pierde la consola y el flasheo
por ese puerto**. Flashear por USB nativo/JTAG o con el botón BOOT.

### Aviso TJA1050

El TJA1050 está especificado para 4.5–5.5 V. A 3.3 V funciona en banco con bus
corto, pero queda fuera de especificación. Si la Fase 1 no es estable, probar
con 5 V y divisor en RXD.

## Compilar

```powershell
. .\scripts\activate-idf61.ps1
cd can-test\raid-i8
idf.py set-target esp32s3
idf.py build

cd ..\env-sens
idf.py set-target esp32s3
idf.py build
```

## Flashear

```powershell
idf.py -p COMx flash monitor
```

## Fase 1 — qué esperar

**RAIDI-8** (cada 500 ms):

```text
I (1234) raid-i8: TX 0x123 seq=42
I (1300) raid-i8: RX id=0x124 dlc=8 data=2A ... 45 53
I (12345) raid-i8: estado=active tx=24 rx=24 (env=24 otros=0) err=0 TEC=0 REC=0
```

**ENV-SENS**:

```text
I (1234) env-sens: RX id=0x123 dlc=8 data=2A ... 52 44
I (1240) env-sens: TX 0x124 eco seq=42
```

- `estado=active`, TEC/REC en 0 y `rx` creciendo → enlace correcto.
- `bus_off` o TEC subiendo → cableado, terminación, alimentación o bitrate.
- `err>0` constante sin RX → revisar CANH/CANL y GND.

## Siguiente fase

- ENV-SENS: nodo CANopen 2 (CANopenNode, DS301) con heartbeat, SDO y TPDO.
- RAIDI-8: NMT master + SDO client + heartbeat consumer + monitor.
