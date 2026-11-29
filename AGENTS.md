# Reglas del proyecto

## Flujo obligatorio por cada cambio

1. Compilar (`idf.py build`).
2. Flashear (`idf.py -p COM4 flash`).
3. **Crear un commit** con un mensaje descriptivo.
4. **Documentar el cambio** en `docs/CHANGELOG.md` (fecha, qué se cambió y por qué).

No se considera terminado un cambio si no está commiteado y documentado.

## Notas del proyecto

- Rama de desarrollo: `dev-esp-idf-6.1`.
- Proyecto ESP-IDF 6.1 en la raíz (`main/`, `components/`).
- `paper-control/` se conserva como referencia del proyecto Arduino original.
- HMI STONE por UART2: TX GPIO14, RX GPIO5, 115200 8N1.
- Expansor PCF8574 en I2C 0x24 (SDA=4, SCL=16):
  - P4/P5: sensores de papel (lógica invertida temporalmente).
  - P6: sensor de vueltas.
  - P7: sensor de test.
  - P0: motor, P2: electroválvula.
- PCA9685 en I2C 0x40 para el PWM del motor.
- NVS con las mismas claves que el firmware original (`global/maxVelocity`, `rollN/spins`, `rollN/name`).
