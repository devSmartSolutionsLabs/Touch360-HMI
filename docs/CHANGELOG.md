# Changelog Touch360 HMI

## 2026-11-29 — Prueba CAN (Fase 1) RAIDI-8 ↔ ENV-SENS

- Se añade `can-test/`, con proyectos ESP-IDF 6.1 independientes (target
  `esp32s3`) que no afectan al build de Touch360:
  - `components/can_link`: driver común sobre el TWAI interno del ESP32-S3
    (API nueva `esp_twai_onchip.h`), cola RX por ISR, contadores y recuperación
    de bus-off.
  - `raid-i8`: envía `0x123` cada 500 ms por TX=GPIO18/RX=GPIO17 y muestra lo
    recibido y el estado de la red.
  - `env-sens`: recibe `0x123` por TX=GPIO43/RX=GPIO44 (UART0) y responde
    `0x124`; la consola por UART0 se pierde a propósito.
- Bitrate 250 kbps, transceptor TJA1050 a 3.3 V, 120 Ω en ambos extremos.
- Documentación de cableado y diagnóstico en `can-test/README.md`.
- Ambos proyectos compilan (`idf.py build`). **Pendiente de flashear** cuando
  las dos placas estén conectadas (solo hay COM5, que es el Touch360).

## 2026-11-29 — Documentación del protocolo HMI

- Se añade `docs/stone_instruction_v25.txt` (referencia del protocolo STONE).
- Se eliminan capturas temporales de depuración (`docs/hmi_*_capture*.txt`).

## 2026-11-29 — Parar en COMPLETED vuelve a IDLE

- En estado COMPLETED (“finish”), el botón **Parar** (`btnStop`) ahora vuelve a
  **IDLE** y reinicia el contador de vueltas actuales a 0.
- Se limpian `spinsAtStop` y `stopReason`; `maxSpinsQuantity` (objetivo del
  rollo) no se modifica.
- `btnStart` pasa de “Reiniciar” a “Iniciar”; la barra y el contador vuelven a 0.
- Nuevo evento de log `COMPLETED->IDLE`.
- Sin cambios en el resto de estados: en RUNNING/PAUSED sigue yendo a STOPPED;
  en IDLE/STOPPED/TEST no hace nada.

## 2026-11-29 — Radios y spinners siempre coherentes por rollo

- **Bug corregido**: editar los spinners de un rollo no seleccionado ya no
  cambia `lblSpinsTotal` en Home. El label y `maxSpinsQuantity` solo se
  actualizan cuando el rollo editado es el seleccionado.
- **Exclusividad de radios**: `selectRoll()` ahora llama siempre a
  `applyRadioToHmi()`, de modo que solo un radio queda marcado aunque la HMI
  no los trate como grupo.
- **0x1031 (`get_checked`)**: ya no cambia la selección cuando ya está
  confirmada. Solo se acepta en el primer sync tras el arranque; después solo
  reafirma la exclusividad. Se ignora también en RUNNING/PAUSED/STOPPED.
- **Al abrir Home o Configuración**: se reafirman el radio seleccionado,
  `lblSpinsTotal` y (en Config) los spinners, evitando derivas al navegar.
- **Debounce de 300 ms** en los clicks de radio para descartar eventos
  duplicados de la HMI.
- Nuevo evento de log `RADIO_SYNC sel=N spins=M` cuando cambia la selección.

## 2026-11-29 — Feedforward con escala real y Ki más rápido

- **Bug corregido**: el feedforward estaba fijo en `400` unidades por rev/s
  aunque `v_max` es configurable. Ahora usa `1200 / v_max`, de modo que si la
  web fija el 100 % en otra velocidad el feedforward sigue siendo correcto.
  Antes, con `v_max ≠ 3`, el motor iba por encima de la referencia (típico
  desvío de ~1 rev/s a alta velocidad).
- **Ki por defecto 10 → 25** para que el integrador corrija el desvío real del
  VFD en segundos en lugar de ~40 s.
- Migración `ctrl/ver = 3`: solo se actualiza el Ki si venía del valor antiguo
  por defecto (< 20); se respetan las ganancias y la `v_max` calibradas.
- Nota de calibración: conviene ajustar `v_max` en la web al valor real de
  rev/s a 1200 unidades para que slider y feedforward coincidan.

## 2026-11-29 — PID, arranque suave y velocidad máxima configurable

- El lazo pasa de PI a **PID** con derivada sobre la medición (sin *derivative
  kick*), filtrada (`0.8·prev + 0.2·nuevo`) por el ruido de 1 pulso/vuelta.
- **Anti-windup condicional**: no integra si la salida está saturada y el error
  empuja en el mismo sentido.
- **Arranque suave**: el empujón mínimo de 80 unidades ya no es un escalón;
  sube linealmente de 0 a 80 en 1500 ms hasta el primer pulso.
- **Límite de pendiente de salida** (slew rate) de 400 unidades/s: la salida
  nunca salta y tarda ~3 s en ir de 0 a 1200 (coincide con la rampa del VFD).
- **Velocidad máxima configurable** (`vMaxScale`): la web fija el 100 % en
  rev/s y el slider de la HMI se interpreta como porcentaje.
- **Aceleración configurable** (`accel`) usada por el perfil de subida y bajada.
- Web → Control de velocidad: campos **Kp, Ki, Kd, v_min, v_max y aceleración**,
  lectura en vivo de real/referencia/salida y guardado en NVS.
- Nuevas claves NVS: `ctrl/kd_x100`, `ctrl/vmax_x1000`, `ctrl/accel_x1000`.
- Migración `ctrl/ver = 2`: al actualizar desde la versión PI se resetean las
  ganancias a los valores suaves por defecto (Kp=50, Ki=10, Kd=2, v_min=0.3,
  v_max=3.0, a=0.5).
- `CTRL_SAVE` registra ahora kp, ki, kd, vmin, vmax y aceleración.

## 2026-11-29 — Lazo cerrado de velocidad

- Velocidad real medida con el sensor de vueltas (1 pulso/vuelta) por flanco,
  filtrada.
- Perfil trapezoidal con `a = 1 rev/s²`, `v_max = 3 rev/s`, `v_min = 0.3`
  (configurable) y pico calculado `sqrt(a·N + v_min²/2)` si no alcanza para
  `v_max`.
- Control PI + feedforward (`K0 = 400 unidades/rev/s`), anti-windup y arranque
  con salida mínima hasta el primer pulso.
- Corte de marcha al alcanzar las vueltas; el arrastre a `v_min` limita el
  sobrepaso por inercia.
- Protección: sin pulsos durante 10 s en marcha → STOPPED (`SENSOR_LOST`).
- Web: sección “Control de velocidad” con Kp, Ki, v_min, velocidad real,
  referencia y salida; guardados en NVS (`ctrl/*`).
- Eventos nuevos: `CTRL_SAVE`, `SENSOR_LOST`; `COMPLETED` incluye la velocidad
  real.

## 2026-11-29 — Iconos de papel inmediatos

- El Watcher actualiza `imgPaperUpV/X` e `imgPaperDownV/X` cada 200 ms
  cuando cambia el estado, igual que el contador de vueltas.
- Ya no hace falta cambiar de página para ver el cambio.
- Se reenvía también en el refresco completo (cada 5 s).
- `paperUpStatus`/`paperDownStatus` ahora son `volatile` (escritas por la
  tarea del motor, leídas por el Watcher).

## 2026-11-29 — Lógica de sensores de papel para campo

- Se revierte la inversión temporal: ahora **LOW = papel presente**,
  **HIGH = corte** (sensores reales activos a bajo).
- `start()` exige ambos sensores presentes; un corte en RUNNING/PAUSED pasa a
  STOPPED con motivo `PAPER_UP`/`PAPER_DOWN`.

## 2026-11-29 — Hora por Internet con respaldo y logs de red

- SNTP (`pool.ntp.org`) al conectar WiFi; zona horaria `PET-5` (Perú).
- La hora se guarda en NVS (`time/last`):
  - al sincronizar,
  - cada 30 minutos,
  - al perder la conexión.
- Al arrancar se recupera la última hora de NVS; sin Internet el reloj sigue
  corriendo desde ese valor (hora “supuesta” = última + tiempo de ejecución).
- Nuevos eventos en el log: `TIME_SYNCED`, `TIME_FROM_NVS`, `TIME_UNSYNCED`,
  `SNTP_START`, `NET_CONNECTED`, `NET_LOST`, `AP_ON`, `AP_OFF`.
- El visor `/logs` muestra estas descripciones en español.

## 2026-11-29 — Fix: /logs daba 404

- El servidor HTTP admite 8 rutas por defecto y ya había 10 registradas, por
  lo que `/logs` y `/logs/raw` no se registraban.
- `max_uri_handlers = 16`.
- El visor queda en `http://<IP>/logs` y el texto crudo en `/logs/raw`.

## 2026-11-29 — Documentación de hardware

- Documentado que el firmware funciona en la placa **KC868-A4S** (Kincony,
  ESP32, 4 MB flash).
- Nuevo `docs/HARDWARE.md` con pines, I²C, PCF8574, PCA9685, particiones y
  red.
- `README.md` y `AGENTS.md` actualizados con la placa compatible.

## 2026-11-29 — Visor de logs en la web

- `/logs` muestra los eventos críticos en una tabla ordenada (más reciente
  primero) con hora, descripción en español y detalle (vueltas, velocidad…).
- Descripciones: BOOT, START, START_REJECTED, PAUSE, RESUME, STOP,
  PAPER_CUT (superior/inferior), COMPLETED, ACK->IDLE, TEST_ON/OFF, RESTART.
- Botón “Descargar texto” (`/logs/raw`) y refresco automático cada 10 s.

## 2026-11-29 — Título web

- El título de la página y la cabecera pasan a **“Bobinadora Automatica”**
  (antes “Bobinadora Touch360”). También el pie de página.

## 2026-11-29 — Interfaz web renovada

- Rediseño oscuro: fondo con degradado, tarjetas, tipografía limpia y acentos
  cian.
- WiFi: lista de redes clicable, mensajes en línea (sin `alert`).
- Firmware: barra de progreso de OTA, botón de instalación habilitado solo si
  hay actualización y la máquina está en IDLE/COMPLETED.
- Estado: tarjetas con el estado de máquina (badge por color), red, IP y heap.
- Botón directo a `/logs`.

## 2026-11-29 — Bloqueo de nombres (edit) por estado

- `edtPaper1/2/3` se deshabilitan en RUNNING, PAUSED y STOPPED.
- `sendConfigValues()` reafirma el bloqueo al abrir Configuración/arrancar HMI.
- Guarda en `0x1070`: si llega un nombre en esos estados se ignora y se
  reenvían los nombres guardados.

## 2026-11-29 — Fase 7: validación de memoria

- Log de heap al arrancar y cada 30 s (`heap` y `heap mínimo`).
- `/status` incluye `heap` libre en tiempo real.
- Stacks de Motor/Watcher fijados en 8 KB; tarea OTA en 8 KB.
- Con WiFi+web+OTA+logs: ~1,14 MB en el slot de 1,75 MB (35 % libre).

## 2026-11-29 — Fase 6: logs críticos en flash interna

- `storage` (384 KB) montada con FATFS + wear levelling en `/storage`.
- Log crítico `/storage/crit.log` con rotación a `crit.old` al superar 128 KB.
- Eventos registrados: BOOT, START, START_REJECTED, PAUSE, RESUME, STOP,
  PAPER_CUT, COMPLETED, ACK->IDLE, TEST_ON/OFF, RESTART.
- Timestamp con hora real si está disponible; si no, uptime.
- Página `/logs` para ver el log desde el navegador.
- Binario: ~1,14 MB (35 % libre del slot OTA).

## 2026-11-29 — Fase 5: IP en el label de estado

- `lbDebug` (Home) muestra el estado del motor y la IP:
  `Motor off. | 192.168.1.23`.
- En modo AP: `Motor off. | 192.168.4.1`; sin red: `| --`.
- Se actualiza solo cuando cambia (caché del Watcher).

## 2026-11-29 — Fase 4: OTA desde GitHub

- La web permite configurar `owner/repo` en NVS (`ota/repo`).
- “Buscar actualización” descarga
  `https://github.com/<repo>/releases/latest/download/version.txt` por HTTPS
  (bundle de certificados) y lo compara con `PROJECT_VER`.
- “Instalar” descarga `touch360_hmi.bin` del mismo release con
  `esp_https_ota`, muestra progreso y reinicia.
- Solo se permite en IDLE o COMPLETED; en otros estados responde error.
- Rollback habilitado; `app_main` marca la app válida al arrancar.
- Binario con WiFi+web+OTA: ~1,09 MB (38 % libre del slot de 1,75 MB).

## 2026-11-29 — Fase 3: servidor web de configuración

- Servidor HTTP siempre activo en el puerto 80 (AP o STA).
- Página `/` con formulario WiFi (SSID, contraseña), botón de escaneo y estado.
- `/scan` devuelve las redes visibles (SSID, RSSI, seguridad).
- `/connect` guarda las credenciales en NVS y reconecta en STA.
- `/wifi/reset` borra las credenciales y reinicia en modo AP.
- `/status` devuelve modo, IP, SSID, versión de firmware y estado de máquina.
- Binario: ~932 KB (48 % libre en el slot de 1,75 MB).

## 2026-11-29 — Fase 2: WiFi AP/STA

- Módulo `network` con WiFi STA/AP y credenciales en NVS (`wifi/ssid`,
  `wifi/pass`).
- Sin credenciales o si falla la conexión: AP `Bobinadora-0001` /
  `20120415H` en `192.168.4.1`.
- Con credenciales: intenta STA (timeout 15 s); al conectar se apaga el AP y
  se reintenta cada 5 s si se pierde la red.
- API para el resto del firmware: `net_is_connected()`, `net_is_ap()`,
  `net_get_ip()`, `net_get_ssid()`, `net_save_credentials()`,
  `net_clear_credentials()`, `net_scan()`.
- Stacks de Motor y Watcher reducidos de 25 KB a 8 KB para dejar heap a WiFi.
- Binario con WiFi: ~898 KB (51 % libre en el slot OTA de 1,75 MB).

## 2026-11-29 — Fase 1: particiones OTA y versión

- Nueva tabla de particiones de 4 MB:
  - `nvs` 24 KB, `otadata` 8 KB, `phy_init` 4 KB
  - `ota_0` y `ota_1` de 1,75 MB cada una
  - `storage` de 384 KB para logs
- `PROJECT_VER = "1.0.0"` para comparar con el release de GitHub.
- `sdkconfig.defaults`: rollback habilitado, bundle de certificados TLS y
  OTA por HTTPS; sin HTTP inseguro.
- Se borró la NVS y se flasheó completo (`erase-flash` + `flash`) por el
  cambio de tabla.

## 2026-11-29 — Bloqueo de spinners y slider por estado

- Spinners (`spinner11..34`): deshabilitados en RUNNING, PAUSED y STOPPED;
  habilitados en IDLE, COMPLETED y TEST.
- Slider de velocidad (`slider1`): deshabilitado solo en STOPPED; permitido en
  RUNNING y PAUSED (y en el resto).
- El Watcher aplica los bloqueos al cambiar de estado, aunque la página
  visible no sea Home.
- `sendConfigValues()` reafirma los bloqueos al abrir Configuración y al
  arrancar la HMI.
- Guardas: en `0x1081` (spinner) en RUNNING/PAUSED/STOPPED se ignora el cambio
  y se reenvían los valores de NVS; en `0x1040/0x1041` (slider) en STOPPED se
  ignora y se restaura el valor guardado.

## 2026-11-29 — Etiquetas de los radios con nombres de NVS

- En Home, `lblSelected1_3` muestra los nombres de los rollos guardados en
  `rollN/name` (array de 3 textos).
- Se envía al entrar a Home, en el refresco completo (arranque de HMI) y
  cuando cambian los nombres.
- Nuevo manejo de `0x1070` (texto editado): al cambiar `edtPaper1/2/3` se
  guarda el nombre en NVS, se actualizan las etiquetas de Home y se refresca
  la interfaz.
- Los nombres también se reenvían en Configuración (`edtPaper1_3`).

## 2026-11-29 — Configuración (spinners, slider y nombres) desde NVS

- El ESP32 envía a la HMI los valores de configuración guardados en NVS:
  - spinners por rollo (`spinner11_14`, `spinner21_24`, `spinner31_34`) con
    array de 4 enteros;
  - slider de velocidad (`slider1`) con `global/maxVelocity`;
  - nombres de rollo (`edtPaper1_3`) con `rollN/name`.
- Se envía al arrancar la HMI (`0x0000`), al abrir `configPage` (`0x2007`),
  al detectar que el ESP32 arrancó con la HMI ya en configuración (`0x2001`)
  y en el primer toque si aún no se había enviado.
- Así, tanto si se reinicia la HMI como si se reinicia el ESP32, la pantalla
  de configuración recupera los valores de NVS.

## 2026-11-29 — Bloqueo de radios en RUNNING/PAUSED/STOPPED

- Los radio buttons `typeSelected1/2/3` se deshabilitan con
  `Stone_HMI_Set_Enable(..., false)` mientras la máquina está en `RUNNING`,
  `PAUSED` o `STOPPED`, y se vuelven a habilitar en IDLE, COMPLETED y TEST.
- El Watcher aplica el bloqueo por estado y lo reenvía en el refresco
  completo (arranque de HMI).
- Guarda en `0x1030`: si llega un cambio de radio en RUNNING/STOPPED se
  ignora, se reafirma la selección actual y se reenvía el bloqueo.
- Al arrancar la HMI (`0x0000`) se reafirma el bloqueo según el estado.

## 2026-11-29 — Sincronización del radio y refresco completo de la UI

- El rollo seleccionado se guarda en NVS (`global/selectedRoll`).
- **Reinicio del ESP32 con la HMI encendida**:
  - se consulta el radio activo con `get_checked` (`0x1031`);
  - al recibir el marcado se adopta (`maxSpins`, `lblSpinsTotal` y NVS);
  - si no hay ninguno marcado o la HMI no responde, se aplica el guardado.
- **Reinicio de la HMI con el ESP32 encendido** (`0x0000`):
  - la HMI arranca sin radio: se fuerza el último guardado con
    `set_value` booleano (`hmi_set_radio()`), marcando uno y desmarcando los
    otros dos;
  - se aplica `maxSpins` y `lblSpinsTotal`;
  - se incrementa una generación de UI para que el Watcher reenvíe todo
    (`btnStart`, `btnStop`, `imgStop`, `lblSpinsCurrent`, `lblSpinsTotal`,
    `barProgress`, `lbDebug`, iconos de papel) en ≤200 ms.
- Debounce de `0x0000` (la HMI lo envía 3 veces) para no triplicar el refresco.
- `Motor` inicializa `maxSpinsQuantity` con el rollo guardado, aun sin
  respuesta de la HMI.

## 2026-11-28 — Fix: Stop ejecutaba Iniciar

- Los botones se comparaban con `strncmp(nombre, data, hmi_msg.len - 3)`, que
  compara dos caracteres menos del nombre. Para `btnStop` (7) + estado
  (`len=8`), `len-3=5` y los primeros 5 caracteres coinciden con `btnStart`
  (“btnSt”), por lo que **Parar ejecutaba la acción de Iniciar**: pausaba en
  RUNNING y desde STOPPED reconocía y volvía a arrancar.
- Ahora se usa `payload_is()` con el **nombre completo** para los seis
  botones (`btnConfig`, `btnHome`, `btnHistory`, `btnLogo`, `btnStart`,
  `btnStop`).
- Resultado: Parar solo detiene (RUNNING/PAUSED → STOPPED) y no hace nada en
  otros estados.

## 2026-11-28 — Fix: la tarea del motor no se creaba

- `Motor::start()` (acción IDLE → RUNNING) ocultaba `Thread::start()`. El
  constructor llamaba a la acción de estado, imprimía “No spins configured” y
  la tarea del motor nunca se creaba; los sensores quedaban en `MISSING` y
  Start respondía “Missing commodities”.
- La acción pasa a `Motor::startMachine()` y el constructor usa
  `Thread::start()`.
- `Control` actualizado a `motor->startMachine()`.
- Arranque esperado: dos “Starting some task…”, “Paper up present” y
  “Paper down present”.

## 2026-11-28 — Nueva máquina de estados

- Un solo enum `MachineState`: `IDLE`, `RUNNING`, `PAUSED`, `STOPPED`,
  `COMPLETED`, `TEST`; el motivo de parada va en `StopReason`
  (`OPERATOR`, `PAPER_UP`, `PAPER_DOWN`, `OTHER`).
- `RunPhase` (`ACCELERATING`, `STEADY`, `DECELERATING`) sustituye al estado
  `RUNNING_WITH_BREAK`: la desaceleración es una fase interna de `RUNNING`.
- Botones:
  - `btnStop` siempre “Parar”; solo detiene desde RUNNING/PAUSED.
  - `btnStart` cambia según estado: Iniciar (IDLE), Pausar (RUNNING),
    Seguir (PAUSED), Nuevo (STOPPED), Reiniciar (COMPLETED).
- Transiciones:
  - `RUNNING/PAUSED --Parar--> STOPPED` (congela la cuenta).
  - `RUNNING/PAUSED --corte--> STOPPED` con motivo de papel.
  - `STOPPED --Nuevo--> IDLE` (resetea a 0).
  - `COMPLETED --Reiniciar--> RUNNING` (resetea a 0 y aplica rampa).
  - `IDLE --Iniciar--> RUNNING` (IDLE ya está en 0, sin reset).
- La cuenta solo se reinicia al salir de STOPPED hacia IDLE y al reiniciar
  desde COMPLETED.
- `TEST` solo desde IDLE y vuelve a IDLE.
- Cambio de rollo (radio) y velocidad (slider `0x1040/0x1041`) permitido en
  marcha/pausa, aplicado en vivo.
- Corregidos: comparación `==` en `previousMotorStatus`, condición de pausa
  siempre verdadera, y `setMaxAngularVelocity` comparando la variable
  equivocada.
- La UI de Home (btnStart, btnStop, imgStop, barra, lbDebug) se deriva del
  estado y del motivo de parada.

## 2026-11-28 — Barra de progreso funcional

- `barProgress` ahora se actualiza con el porcentaje calculado
  `vueltas_actuales * 100 / vueltas_totales` en cualquier estado del motor
  (no solo en marcha).
- Se fija el máximo de la barra con `Stone_HMI_Set_Max(..., 100)`.
- El valor se envía como entero con `hmi_set_progress()` (el manual STONE usa
  `value` entero para `progress_bar`), en lugar de real.
- Al finalizar el ciclo se fuerza 100 y al reiniciar vuelve a 0.

## 2026-11-28 — Spinners, radio buttons y contador

- Spinners de configuración (`0x1081`, `spinner11..34`) guardan cada dígito en
  su rollo mediante `Control::setRollQuantity()` (NVS) y actualizan
  `lblSpinsTotal`.
- Radio buttons (`0x1030`, `typeSelected1/2/3`): toman las vueltas guardadas,
  las asignan a `Motor::setMaxSpinsQuantity()` y reinician el contador actual.
- `maxSpinsQuantity` ahora es `volatile` (lo escribe la tarea HMI y lo lee la
  tarea del motor).
- `lblSpinsCurrent` se actualiza siempre con `Motor::getCurrentSpinsQuantity()`,
  sin importar el estado.

## 2026-11-28 — Sincronización de pantalla al arrancar

- Al iniciar el ESP32 se consulta la ventana actual con
  `Stone_HMI_Get_Displayed_Win()` (`0x2001`) y se reintenta hasta obtener
  respuesta.
- La ventana también se actualiza con los eventos `0x2007`.
- El comando de arranque de la HMI (`0x0000`) fija `home_page`.

## 2026-11-28 — Indicadores de papel

- Se alternan `imgPaperUpV`/`imgPaperUpX` y `imgPaperDownV`/`imgPaperDownX`
  según el estado de los sensores, mostrando solo uno de cada par.
- `set_visible` se envía con `type:"widget"` (manual STONE V2.5RC, sección
  3.2) mediante `hmi_set_image_visible()`.
- Se envían al arrancar, al abrir ventana y durante cada toque, con caché.
- La lógica de los sensores de papel está invertida temporalmente porque no
  hay sensores conectados. Debe revertirse al instalarlos.

## 2026-11-28 — Port a ESP-IDF 6.1

- Se reemplazó el proyecto ESP-IDF anterior por el código de la rama
  `update/hmi-interconnection`, manteniendo sus fuentes:
  `Control`, `Motor`, `Watcher`, `Thread`, `Stone_HMI_*` (driver STONE 2024)
  y `yyjson`.
- Capa de compatibilidad Arduino → ESP-IDF en `components/arduino_compat`:
  - `String`, `Serial`/`Serial2` con `onReceive` sobre eventos UART.
  - `Preferences` sobre NVS.
  - `pinMode`/`digitalWrite`/`digitalRead` sobre `driver/gpio`.
  - `Wire`, `Adafruit_PCF8574` y `Adafruit_PWMServoDriver` sobre `i2c_master`.
- Comunicación HMI con el driver oficial STONE 2024 (`Stone_HMI_Send/Recv`,
  comandos y yyjson).
