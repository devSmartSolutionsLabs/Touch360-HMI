# Auditoría del código — Touch360-HMI (paper-control)

- **Repositorio:** Touch360-HMI
- **Componente auditado:** `paper-control/` (firmware ESP32)
- **Último commit:** `5d5153c` — 2024-07-26 (≈2 años de antigüedad)
- **Fecha de auditoría:** 2026-11-28
- **Alcance:** revisión estática de todos los fuentes versionados (`src/`, `include/`), configuración de PlatformIO y flujo de tareas. No se modificó código de producción.

---

## 1. Entendimiento del sistema

El firmware implementa el control de una máquina de papel con pantalla HMI STONE. La arquitectura es de **singletons + tareas FreeRTOS**:

| Clase | Rol | Tarea |
|---|---|---|
| `Control` | Estado global: rollos, preferencias NVS, colas de mensajes y de logs, estado de la pantalla | — (singleton) |
| `Thread` | Clase base de tareas; crea la tarea FreeRTOS y guarda el puntero a `Control` | base |
| `Motor` | Máquina de estados del motor, lectura de sensores vía PCF8574, PWM vía PCA9685 | `mtr` (core 0) |
| `Display` | Puente serie con la HMI STONE: recibe eventos y envía comandos JSON | `hmi` (core 0) |
| `Watcher` | Refresca la UI cada 200 ms según el estado del motor | `wtc` (core 1 por defecto) |
| `Glooger` | Envía los eventos a Google Sheets | `ggl` (core 0) |
| `Network` | WiFi, OTA (ElegantOTA) y servidor web asíncrono | callbacks WiFi |

Flujo principal:

```
HMI STONE --Serial2--> Display::parseIncome --> Motor (toggle/halt, config)
                                         \--> Control (rollos, NVS, colas)
Motor --PCA9685/PCF8574--> hardware
Motor/Watcher/Network --addGloog--> Control::gloogerQueue --> Glooger --> Google Sheets
Motor/Watcher/Display --messagesQueue--> Display --> Serial2 --> HMI STONE
```

`Motor` concentra la lógica crítica: arranque, frenado progresivo (`RUNNING_WITH_BREAK`), parada por fin de rollo y parada de emergencia por sensor de papel cortado.

---

## 2. Estado de compilación (bloqueante)

El repositorio **no compila tal como está**. Faltan archivos necesarios que están en `.gitignore` (`paper-control/.gitignore`):

- `include/Queue.h`
- `include/stone.h`
- `include/private.hpp` (credenciales WiFi + clave de Google)
- `src/stone_receive.cpp`
- `src/stone_receive_group.cpp`
- `src/stone_transport.cpp`

Consecuencias:

1. No hay forma de reproducir el build ni de ejecutar CI.
2. Las credenciales y la API de STONE se distribuyen fuera de Git: no hay garantía de versión ni de que coincidan con el código actual.
3. `platformio.ini` no fija versión de plataforma (`platform = espressif32` sin versión), por lo que un build de 2026 puede fallar o cambiar de comportamiento.

**Acción mínima:** documentar/versionar los stubs (sin secretos), fijar `platform = espressif32@6.x` y añadir un `env:native` de pruebas.

---

## 3. Resumen de hallazgos

| ID | Severidad | Ubicación | Hallazgo |
|---|---|---|---|
| C1 | Crítico | `Motor.cpp:252,258` | `==` en lugar de `=` al actualizar `previousMotorStatus`; además la condición es una tautología |
| C2 | Crítico | `Glooger.cpp:60-61,78-79,93` | Solo se envía el **último** log y el **último** stock de cada lote |
| C3 | Crítico | `Control.cpp:104` | `setNetworkPassword` guarda la contraseña en la clave `netSsid` |
| C4 | Crítico | `Control.cpp:124-132`, `Glooger.cpp` | Nunca se configura NTP y nunca se llama `GSheet.loop()`: timestamps en 0 y token que caduca |
| C5 | Crítico | `Control.hpp:58,63`, todos los `push/pop` | Colas compartidas entre 4 tareas sin sincronización |
| C6 | Alto | `Watcher.cpp:92,106` | División por cero si `maxSpinsQuantity == 0` → `"value":nan` |
| A1 | Alto | `Control.cpp:18` | `char strRoll[5]` desborda con `"roll0"` |
| A2 | Alto | `Network.cpp:8,75` | `--remainingAttempts` en `uint32_t` desborda a 4 294 967 295 |
| A3 | Alto | `Motor.cpp:69-76` | Se valida y recorta el campo equivocado (`angularVelocity` en vez de `maxAngularVelocity`) |
| A4 | Alto | `Motor.cpp:52-59` | `>` en vez de `>=`: la velocidad supera el máximo en 1 |
| A5 | Alto | `Display.cpp:122-217` | `break` ausentes (fall-through) y valores de spinner sin validar |
| A6 | Alto | `Display.cpp:87` | El botón "Parar"/"Nuevo" ejecuta parada de emergencia (`halt()`), no pausa/fin |
| A7 | Alto | `Motor.cpp:197-214` | Si el PCF8574 no responde se continúa operando a ciegas |
| A8 | Alto | `Motor.cpp:16,150-159` | `secondHandTimer` compartido sin protección entre callback y tareas |
| A9 | Alto | `Motor.cpp:232-248` | El modo TEST se puede activar desde cualquier estado e ignora sensores |
| M1 | Medio | `Display.cpp:220-253` | La vista se deduce por `STONER.len` (números mágicos 9/10/11/7) |
| M2 | Medio | `Glooger.cpp:50-122` | Si `append` falla, los datos ya se sacaron de la cola y se pierden |
| M3 | Medio | `Glooger.cpp:55` | `sprintf("%d", time_t de 64 bits)` → truncación/UB |
| M4 | Medio | `Glooger.cpp:55` | Zona horaria fija `-5h` |
| M5 | Medio | `Watcher.cpp:53-106` | Reenvía la UI completa cada 200 ms aunque no cambie |
| M6 | Medio | `Motor.cpp:291-322` | Sensores de papel sin debounce → falsos `PAUSED_BY_ERROR` |
| M7 | Medio | `Display.cpp:152-161,223,234` | Nombres de rollo se interpolan en JSON sin escapar |
| M8 | Medio | `Control.cpp:56-78` | `setRollQuantity` no valida `position` ni el dígito (0-9); desborda `unsigned` |
| M9 | Medio | `Control.cpp:28-31`, `Network.cpp:64` | Reentrada/deadlock potencial de singletons desde la tarea WiFi |
| M10 | Medio | `Thread.cpp:12-27` | `start()` no comprueba `xTaskCreate`; `stop()` vacío; 25 000 bytes por tarea |
| M11 | Medio | `Display.cpp:56-72` | Se leen globales de STONE antes de validar `cmd` y sin verificar terminador |
| M12 | Medio | `Network.cpp:27-29` | OTA sin autenticación expuesto en la LAN |
| M13 | Medio | `Network.cpp:49` | `WiFi.disconnect(true)` borra credenciales guardadas en NVS |
| M14 | Medio | `Control.cpp:77` | `Preferences::put*` en cada clic del spinner → desgaste de flash |
| B1 | Bajo | `Control.cpp:37-49` | Comentarios contradicen el valor escrito en los pines |
| B2 | Bajo | `Watcher.cpp:92,106` | `ceil()` devuelve `double` → `"45.00"` en el JSON |
| B3 | Bajo | `Display.cpp:78-114` | `startsWith` acepta prefijos (`btnStart2`) |
| B4 | Bajo | `Motor.cpp:16-17` | Constructor `Motor()` muerto y sin inicializar |
| B5 | Bajo | `Control.cpp:124` | Variable `now` sin usar |
| B6 | Bajo | `Motor.cpp:177` | `xDelayForPrinting` sin usar |
| B7 | Bajo | `Motor.cpp:11` | `IRAM_ATTR` innecesario: el timer usa `ESP_TIMER_TASK` |
| B8 | Bajo | `Watcher.cpp:85` | Uso redundante de `Motor::getInstance()` |

---

## 4. Detalle de hallazgos críticos y altos

### C1. El estado anterior del motor nunca se actualiza

`Motor.cpp:251-262`:

```cpp
if(previousMotorStatus != Status::RUNNING && this->status == Status::RUNNING) {
    previousMotorStatus == this->status;   // comparación, no asignación
    ...
}
if((this->status == Status::PAUSED || this->status == Status::HALTED) &&
   (previousMotorStatus != Status::PAUSED || previousMotorStatus != Status::HALTED)) {
    previousMotorStatus == this->status;   // comparación, no asignación
    ...
}
```

Dos defectos en el mismo bloque:

1. `==` en lugar de `=`: `previousMotorStatus` se queda en `OFF` para siempre.
2. La segunda condición es **siempre verdadera** (`x != A || x != B` es tautología), y debería ser `&&`.

Efecto: las ramas de arranque/parada se ejecutan en **cada iteración del bucle** (cada ~1 ms), reescribiendo pines y PWM por I2C continuamente. Enmascara el frenado, genera tráfico I2C y hace que el comportamiento dependa de tiempos. Es el bug más grave del firmware.

**Corrección:** `previousMotorStatus = this->status;` y `(previousMotorStatus != Status::PAUSED && previousMotorStatus != Status::HALTED)`.

### C2. Glooger descarta todos los registros menos el último

En `Glooger.cpp:60-61` (LOG) y `78-79` (STOCK) siempre se escribe en el mismo índice:

```cpp
valueRangeLog.set("values/[0]/[0]", epochWithFormula);
valueRangeLog.set("values/[1]/[0]", epochWithFormula);
...
valueRangeLog.set("values/[2]/[0]", textoEstado);
```

`logIndex`/`stockIndex` se incrementan pero **nunca se usan en la ruta**. Cada iteración sobrescribe la anterior, así que de un lote de N eventos solo se envía el último de cada tipo.

**Corrección:** usar `values/[2]/[i]` (COLUMNS) o `values/[i]/[n]` (ROWS) con `logIndex`/`stockIndex`.

### C3. Contraseña de red guardada con la clave equivocada

`Control.cpp:101-105`:

```cpp
void Control::setNetworkPassword(String networkPassword) {
    Network::PASSWORD = networkPassword;
    this->preferences.putString("netSsid", networkPassword);  // debe ser "netPassword"
}
```

Efecto: se corrompe el SSID persistido y la contraseña nunca se guarda. Tras reiniciar, la red no conecta. Además ninguno de los dos setters llama a `Network::connect()` pese a que el comentario del header dice "Call it when change the credentials".

### C4. Nunca se sincroniza la hora ni se refresca el token de Google

- No existe ninguna llamada a `configTime`, `sntp` o `settimeofday` en todo el repositorio.
- `Control::addGloog` usa `getLocalTime()`, que falla siempre → `unixtime = 0`.
- `Glooger` envía `=EPOCHTODATE(-18000)` (0 − 5 h) y `%d` sobre un `time_t` de 64 bits.
- No se llama a `GSheet.loop()` en ninguna parte; la librería lo necesita para refrescar el token OAuth, que caduca en ~1 h.

Efecto añadido y más grave que el anterior: `getLocalTime()` de Arduino-ESP32 espera por defecto **hasta 5 segundos** (bucle con `delay(10)`) antes de devolver `false`. Como `addGloog` se invoca desde la tarea del motor y desde la de la pantalla, cada evento bloquea esa tarea 5 s; `toggleStatus`/`stop`/`halt` emiten **dos** logs, es decir, **10 s de bloqueo**. Con WiFi conectado pero sin NTP, arrancar o parar el motor congela la UI y el bucle de control durante 10 s.

Efecto en los datos: los registros de Google Sheets quedan con fecha inválida y, tras una hora, dejan de enviarse.

### C5. Colas sin sincronización entre tareas

`messagesQueue` se escribe desde `Motor`, `Watcher`, `Display` y `Network` (vía `addGloog` no, pero sí mensajes), y se lee desde `Display`. `gloogerQueue` se escribe desde `Motor` y desde la tarea WiFi, y se lee desde `Glooger`.

`Queue.h` (Arduino-Queue de sdesalas) es un contenedor de array **sin mutex**. Con cuatro tareas concurrentes hay riesgo real de corrupción de índices, lecturas inconsistentes y pérdida de mensajes. `Queue::push` devuelve `bool` y **todos** los llamadores lo ignoran.

**Corrección:** `FreeRTOS` `QueueHandle_t` o `std::mutex` + `std::deque`; comprobar el resultado de `push`.

### C6. División por cero en la barra de progreso

`Watcher.cpp:92,106`:

```cpp
ceil((1.0f * currentSpins) / motor->getMaxSpinsQuantity() * 100)
```

Con `maxSpinsQuantity == 0` (estado inicial o rollo sin configurar) el resultado es `NaN`. `String(NaN)` produce `"nan"` o `"ovf"`, generando JSON inválido para la HMI. Además `Motor::run` (`Motor.cpp:335`) para inmediatamente porque `0 >= 0`.

### A1. Desbordamiento de buffer en `Control`

```cpp
char strRoll[5];
sprintf(strRoll, "roll%d", rollIndex);  // "roll0" = 5 caracteres + '\0'
```

Necesita `char strRoll[6]`. Es un desbordamiento de pila de 1 byte en el constructor de `Control`, justo al arrancar.

### A2. Contador de reintentos sin signo

`remainingAttempts` es `uint32_t`. Cuando llega a 0, `--remainingAttempts > 0` lo convierte en `4 294 967 295`, provocando una tormenta de reconexiones indefinida en lugar de detenerse en `MAX_ATTEMPTS_QUANTITY`. Debe ser `if (remainingAttempts > 0) { --remainingAttempts; ... }`.

### A3. Límite de velocidad mal aplicado

`Motor::setMaxAngularVelocity` compara `angularVelocity` (velocidad actual) contra `MAX_MOTOR_VELOCITY` y recorta `angularVelocity`, no `maxAngularVelocity`. Un valor de slider de 5000 se guarda tal cual; el recorte real ocurre después en `run()` (`Motor.cpp:227`). Tampoco se rechazan valores negativos.

### A4 y arranque con máximo 0

`incrementAngularVelocity` usa `>` en vez de `>=`, por lo que la velocidad puede superar `maxAngularVelocity` en 1. Peor: `Control::getMaxVelocity()` devuelve 0 por defecto y `Motor` arranca con `maxAngularVelocity = 0`; la velocidad oscila entre 0 y 1 hasta que el usuario mueve el slider de configuración. El motor "no arranca" en un equipo recién flasheado.

### A5. Fall-through y falta de validación en `Display`

- `case 4144` no termina en `break` y cae en `4161`, `4208` y `4225`.
- `case 4161` cae en `4208`; `case 4208` cae en `4225`.
- Los valores `STONER.long_value` se pasan a `setRollQuantity` sin comprobar rango (0-9) ni signo. Un `long_value` negativo se convierte a `unsigned` gigante y corrompe el contador de vueltas.
- `STONER.float_value` se convierte implícitamente a `int` en `saveMaxVelocity`.

### A6. Semántica de los botones

`Display.cpp:87` llama a `Motor::halt()` (por defecto `HALTED`, parada de emergencia) para el botón "Parar". Cuando el motor está `FINISHED` ese mismo botón muestra "Nuevo", pero `halt()` no prepara un rollo nuevo: pasa a `HALTED`, registra "Detenido por emergencia" y borra el conteo. La UI y los logs dicen cosas distintas.

### A7. PCF8574 ausente

Si `remoteControl.begin(0x24, &Wire)` falla, solo se imprime un mensaje y se sigue usando el objeto. `digitalRead` devolverá `0xFF` (todo HIGH): no hay TEST, ambos papeles se marcan `CUT` y, si el motor está corriendo, se dispara `PAUSED_BY_ERROR`. Debería bloquear el arranque o entrar en estado seguro.

### A8. Timer compartido sin protección

`secondHandTimer` se crea/detiene desde `Motor::toggleStatus`, `Motor::stop`, `Motor::halt` y desde el propio callback `interruptMotorSecondHand` (que además lo pone a `nullptr` mientras se ejecuta). Dos tareas pueden crear dos timers o dejar el puntero inconsistente. No hay mutex ni sección crítica.

### A9. Modo TEST peligroso

`Motor.cpp:232` activa TEST con solo leer bajo el pin, desde cualquier estado, sin comprobar que el motor esté detenido ni que haya papel. Además `run()` continúa el resto del bucle y puede disparar la parada por error mientras está en TEST.

---

## 5. Riesgos de concurrencia (transversal)

| Recurso | Escritores | Lectores | Protección |
|---|---|---|---|
| `Motor::status` | Motor (tarea), Display (tarea) | Watcher, callback timer | solo `volatile` |
| `angularVelocity` | callback timer, Display, Motor | Motor, Watcher | solo `volatile` |
| `currentSpinsQuantity` | Motor, Display | Watcher, Motor | solo `volatile` |
| `paperUp/DownStatus` | Motor | Watcher | sin protección |
| `messagesQueue` | Motor, Watcher, Display | Display | ninguna |
| `gloogerQueue` | Motor, WiFi task | Glooger | ninguna |
| `Control::view` | Display | Watcher | ninguna |
| `displayStatus` | Display, Motor, Watcher | Display | ninguna |

`volatile` no aporta atomicidad ni orden entre tareas. En ESP32 los enteros de 32 bits alineados se leen/escriben atómicamente, pero las secuencias (leer-modificar-escribir, comprobar-y-actuar) no. Ejemplo: `Watcher` puede leer `currentSpins > 0` y `maxSpins == 0` en medio de un cambio y dividir por cero.

---

## 6. Seguridad

1. **OTA sin autenticación** (`ElegantOTA.begin` sin usuario/contraseña): cualquiera en la misma red puede reflashear el equipo.
2. **Credenciales y clave privada de Google** embebidas en el firmware (`private.hpp`), recuperables por volcado de flash.
3. **Servidor web** expuesto en el puerto 80 con una única ruta, sin TLS.
4. **Sin watchdog** (`esp_task_wdt`): un bloqueo en `Display`/`Motor` deja la máquina sin supervisión.
5. **Nombres de rollo sin escapar** dentro de JSON: una comilla en el nombre rompe el protocolo hacia la HMI.

---

## 7. Calidad y mantenibilidad

- Sin pruebas automatizadas ni entorno de test (`test/` no existe, no hay `env:native`).
- Sin CI, sin linter, sin `platformio` versionado.
- Duplicación masiva de literales JSON en `Motor`, `Watcher` y `Display`; no hay una capa de construcción de comandos.
- Código de logs replicado dos veces (LOG/STOCK) con una cadena de ternarios de 11 niveles.
- Dependencias sin versión fijada y APIs de terceros (`stone.h`, `Queue.h`) fuera del repo.
- Comentarios obsoletos/contradictorios (pines, "words" en el stack de `Thread`).
- `Thread` no tiene destructor virtual y `stop()` está vacío.

---

## 8. Prioridad recomendada de corrección

1. **C1** (actualización de `previousMotorStatus` y tautología) — afecta el control físico.
2. **C3** (clave `netSsid`/`netPassword`) y **A1** (desbordamiento de pila).
3. **C4** (NTP + `GSheet.loop`) y **C2** (índices del lote de Google Sheets).
4. **C5** (colas thread-safe) y **C6/A3/A4** (velocidad y división por cero).
5. **A6/A7/A9** (seguridad funcional de la máquina).
6. **A5/M8/M7** (validación de entradas y escapado de JSON).
7. Infraestructura: stubs de compilación, `platformio.ini` fijado, `env:native`, CI.

---

## 9. Cómo reproducir el análisis

```powershell
cd paper-control
pio run                 # fallará por Queue.h, stone.h, private.hpp y stone_receive*.cpp ausentes
```

Búsquedas usadas:

```powershell
rg "configTime|GSheet\.loop|ElegantOTA\.loop" paper-control
rg "previousMotorStatus|remainingAttempts|secondHandTimer" paper-control
rg "messagesQueue|gloogerQueue" paper-control
```
