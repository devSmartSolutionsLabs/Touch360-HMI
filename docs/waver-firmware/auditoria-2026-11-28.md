# Auditoría del código — waver-firmware

- **Repositorio:** waver-firmware (`https://github.com/SmartSolutionsLabs/waver-firmware.git`)
- **Rama auditada:** `dev-change-microcontroller` @ `64cfc6a` (2025-03-11)
- **Working tree:** `platformio.ini` modificado sin commitear (`PSRAM=enable`)
- **MCU:** ESP32-S3 DevKitC-1 (existe también el entorno `esp32-dev`)
- **Framework:** Arduino + PlatformIO
- **API STONE:** `V2.1` (`include/Stone_HMI_Define.h:41`)
- **JSON:** yyjson `0.10.0` vendorizado (`include/yyjson.h:539`)
- **Fecha de auditoría:** 2026-11-28
- **Alcance:** revisión estática de `src/`, `include/`, `platformio.ini` y de la dependencia `SmartControllerFirmware` usada en el build. No se modificó código ni configuración.

> Estado del build: existen artefactos previos en `.pio/build/esp32-s3-dev/` (`firmware.bin`, `firmware.map`), generados con `PSRAM=enable`. En esta auditoría no se re-ejecutó `pio run`.

---

## 1. Contexto: qué es este proyecto

`waver-firmware` es un **prototipo de banco** para la nueva API binaria de pantallas STONE. No es aún un producto: `Motor` y `Sensor` están vacíos, el histórico es una tabla de prueba y la señal mostrada es una senoide generada en el propio firmware.

Lo que sí está implementado:

- Recepción de tramas STONE con CRC por `Serial2`.
- Envío de comandos de widgets mediante `yyjson` y la API `Stone_HMI_*`.
- Navegación entre páginas y botones `btn_start` / `btn_stop`.
- Gráfico de línea alimentado punto a punto.
- Grabación de un `DataBuffer` por barrido en tarjeta SD.

### Diferencia con Touch360-HMI (2024)

Touch360 envía JSON crudo `ST<{...}>ET` y recibe con un flag global. Waver usa la API V2.1 del fabricante, que es **asimétrica**:

```text
MCU -> HMI:  ST< JSON >ET
HMI -> MCU:  ST< cmd(2B BE) len(2B BE) JSON >ET CRC16(2B)
```

Solo la recepción lleva `cmd`, `len` y CRC; el envío conserva el JSON legado. El parser valida CRC. **El enfoque es mejor**; los defectos están en la integración (buffers, entrega de tramas, SD y caudal).

---

## 2. Arquitectura observada

```
HMI STONE --Serial2--> Waver::beginSerialPort (onReceive)
                         └─ Uart_HMI_Data_Analysis → hmi_msg
                              └─ Waver::processMessage → Surfer::handlePush / Stone_HMI_Open_Win

Surfer (tarea FreeRTOS, core 1) --Stone_HMI_Series_Push_Set_Value--> Serial2 --> HMI
                                --Record::append--> SD (DataBuffer de 400 B)

Waver --modulesPointer[0]--> Surfer
Surfer --(sin uso)--> Motor, Sensor
```

Capas:

| Capa | Elementos |
|---|---|
| Aplicación | `Waver` (deriva de `Application`) |
| Módulos | `Surfer`, `Motor`, `Sensor` (derivan de `Module`) |
| Framework | `Application`, `Module`, `Thread`, `Observer`, `Publisher` (dependencia Git) |
| Persistencia | `Record`, `Data`, `DataBuffer`, `SD`, `File` |
| API STONE | `Stone_HMI_Recv`, `Stone_HMI_Send`, `Stone_HMI_CmdGeneral`, `Stone_HMI_CmdSystem`, `Stone_HMI_CmdWidget` |
| Terceros | yyjson 0.10.0, Arduino ESP32, `SmartControllerFirmware` |

---

## 3. Resumen de hallazgos

### 3.1 Código del proyecto

| ID | Severidad | Ubicación | Hallazgo |
|---|---|---|---|
| C4 | Crítico | `src/Waver.cpp:18-26` | El buffer de recepción no se reinicia al llenarse: escribe fuera de rango y sigue creciendo |
| C5 | Crítico | `src/Surfer.cpp:33-48,68` | `DataBuffer` sin inicializar; ≈86 % del registro SD son bytes basura |
| C6 | Crítico | `src/Surfer.cpp:55-64` + `src/Stone_HMI_Send.cpp:109` | Un frame por punto a 1 kHz satura UART 115200 (~100 fps reales) |
| A1 | Bajo | `src/Waver.cpp:104-106` | Comandos de setup con JSON legado directo; el formato es correcto, pero evitan la capa de envío y no comprueban resultado |
| A2 | Alto | `src/Waver.cpp:53-80` | `len - 3` puede desbordar si `len < 3`; comparación por prefijo |
| A3 | Alto | `src/Waver.cpp:88-92` | Reserva 6 punteros de módulo y solo inicializa `[0]`; el destructor recorre los 6 |
| A4 | Alto | `src/Surfer.cpp:26` | `random()` sin semilla; nombres repetidos y `FILE_APPEND` mezcla sesiones |
| A5 | Alto | `src/Surfer.cpp:24,69,80-84` | `stopRecord` sin sincronización; carrera `suspend()`/`resume()` |
| A6 | Alto | `src/Record.cpp:11-12` | Ambos CS en LOW antes de `SD.begin()` |
| A7 | Alto | `src/Record.cpp:65-79` | `openForRead` no marca `openFile`; `start()` puede abrir otro archivo encima |
| A8 | Alto | `src/Waver.cpp:48` | El ACK de boot del HMI se ignora: tras reiniciar la HMI no se reenvía la configuración |
| A9 | Alto | `src/Stone_HMI_Send.cpp:109-110` | `Stone_HMI_Transmit_Data` siempre retorna 0 y usa `Serial2` hardcodeado |

### 3.2 API STONE vendorizada

| ID | Severidad | Ubicación | Hallazgo |
|---|---|---|---|
| C1 | Crítico | `src/Stone_HMI_Recv.cpp:129` | `memcpy(hmi_msg.data, ..., len)` sin límite: `data[256]` y `len` de hasta 65535 |
| C2 | Crítico | `src/Stone_HMI_Recv.cpp:145-156` | No compacta el buffer tras consumir una trama: puede reprocesar la anterior |
| C3 | Crítico | `src/Stone_HMI_Recv.cpp:116-144` + `src/Waver.cpp:23,31` | Varias tramas en un chunk: solo se entrega la última |
| M1 | Medio | `src/Stone_HMI_Recv.cpp:114,121` | `>12` descarta tramas de longitud 0; lectura fuera de rango antes de comprobar límites |
| M2 | Medio | `src/Stone_HMI_CmdWidget.cpp:2250` | `Stone_HMI_Series_Push_Set_Value` rechaza valores negativos |
| M3 | Medio | `src/Stone_HMI_CmdWidget.cpp:42-71` | `write_hex_to_float` usa una unión estática global (no reentrante) |
| M4 | Bajo | `src/Stone_HMI_Send.cpp:54,66` | Buffer de 1024 B en pila y `malloc` por comando; umbral con `<` en vez de `<=` |
| M5 | Bajo | `src/Stone_HMI_Recv.cpp:100-112` | Rama de desbordamiento copia sin comprobar `temp_len + size <= 1024` |

### 3.3 Infraestructura y calidad

| ID | Severidad | Ubicación | Hallazgo |
|---|---|---|---|
| M6 | Medio | `platformio.ini:11,17` | Plataforma sin versión y librería desde `master`: build no reproducible |
| M7 | Medio | `platformio.ini:27` | `PSRAM=enable` sin commitear; el build actual no coincide con HEAD |
| M8 | Medio | `src/Waver.cpp:101` | `initializeModulesPointerArray(6)` con un solo módulo real |
| M9 | Medio | `src/Surfer.cpp:56,66` | `debugText` se envía con datos del ciclo anterior; `%d` sobre `millis()` |
| M10 | Medio | `src/Surfer.cpp:65` | Divide por 72 cuando el bucle produce 71 muestras |
| M11 | Bajo | `include/Data.hpp` | Formato binario sin versión, cabecera, CRC ni endianness documentado |
| M12 | Bajo | `src/Surfer.cpp:89-93` | `handleDistance()` y `store()` vacíos; `Motor` y `Sensor` no se usan |
| M13 | Bajo | `.pio/`, sin `test/` | Sin pruebas ni CI; artefactos de build ignorados |

---

## 4. Detalle de hallazgos críticos

### C1 + M1. Desbordamiento del buffer de comando en recepción

`include/Stone_HMI_Define.h`:

```c
#define HMI_MAX_DATA_LEN 256
typedef struct {
    uint16_t cmd;
    uint16_t len;
    uint8_t  data[HMI_MAX_DATA_LEN];
    uint16_t crc;
} HMI_ProtocolMsg;
```

`src/Stone_HMI_Recv.cpp:129`:

```c
memcpy(hmi_msg.data, &Uart_RecvTotalBuf[i+7], len);
```

`len` se lee de la trama (`i+5`, `i+6`) y **no se compara con 256**. Una trama con `len > 256` corrompe la memoria global adyacente a `hmi_msg`. El CRC no protege de esto: una trama bien formada y con CRC válido puede tener `len = 1000`.

Además, la comprobación del trailer lee `Uart_RecvTotalBuf[i+len+7]` **antes** de validar `(i+len+7+5) <= Uart_RevTotalLen`; la condición usa `&&` y el orden de evaluación provoca una lectura fuera del buffer global de 1024 B.

**Corrección mínima:**

```c
if (len > HMI_MAX_DATA_LEN) { /* descartar y resincronizar */ }
if ((uint32_t)i + len + 12 > Uart_RevTotalLen) { /* esperar más datos */ }
```

### C2. Tramas duplicadas por falta de compactación

Al final de `Uart_HMI_Data_Analysis`:

```c
if(next_start_index >= Uart_RevTotalLen) {
    next_start_index = 0;
    Uart_RevTotalLen = 0;
}
else {
    Serial.print("data deal error...");
}
```

Si se consume una trama completa y queda un byte de la siguiente, `next_start_index < Uart_RevTotalLen` y **no se mueve el resto al inicio ni se descarta**. En la siguiente llamada se vuelve a escanear desde 0 y la trama ya procesada se reconoce otra vez. Con un flujo continuo de botones esto produce acciones duplicadas (abrir ventana dos veces, arrancar/parar dos veces).

La solución es compactar:

```c
memmove(Uart_RecvTotalBuf, &Uart_RecvTotalBuf[next_start_index],
        Uart_RevTotalLen - next_start_index);
Uart_RevTotalLen -= next_start_index;
```

o descartar el buffer si no se puede resincronizar.

### C3. Solo se entrega la última trama del chunk

`Uart_HMI_Data_Analysis` recorre todas las tramas válidas del buffer y, para cada una, sobrescribe el **mismo** `hmi_msg`. Al final retorna `1` una sola vez. `Waver.cpp:23` y `:31` llaman a `processMessage` una única vez, por lo que solo se atiende la última trama.

Agrava el problema que `Waver::processMessage` ignora los parámetros `message`/`length` y usa el global `hmi_msg`.

**Corrección:** que el parser entregue un contador o invoque un callback por trama, y que `processMessage` reciba copia de la trama.

### C4. Desbordamiento del buffer de `onReceive`

`src/Waver.cpp:16-27`:

```cpp
buffer[bufferCharPosition] = c;
bufferCharPosition++;
if (bufferCharPosition >= APPLICATION_SERIAL_BUFFER_SIZE) {
    if (Uart_HMI_Data_Analysis(buffer, bufferCharPosition)) {
        this->processMessage(nullptr, 0, false);
    }
    // falta bufferCharPosition = 0;
}
```

`APPLICATION_SERIAL_BUFFER_SIZE` es 512. Al llenarse, se procesa pero **no se reinicia el índice**. El siguiente byte se escribe en `buffer[512]` y, si el flujo continúa, en `buffer[513]`, etc. El buffer es `static` dentro del lambda: la escritura corrompe memoria estática/global.

El `bufferCharPosition = 0` del final (`Waver.cpp:35`) solo se ejecuta cuando termina el callback, no cuando se llena.

### C5. El registro en SD contiene memoria sin inicializar

`src/Surfer.cpp:33-48`:

```cpp
DataBuffer databuffer;          // sin inicializar
Data data[10];
for(int i = 0; i < 10; i++){
    data[i].read3 = 2.3f;       // solo 2 de 10 campos
    data[i].read9 = 9.8f;
}
databuffer.data1 = data[0];
...
databuffer.data6 = data[5];
databuffer.data10 = data[9];    // data7, data8 y data9 no se asignan
```

Se escriben 400 B (`sizeof(DataBuffer)`) con `Record::append`, pero:

- `data7`, `data8` y `data9` del buffer nunca se asignan.
- En cada `Data` asignado, solo `read3` y `read9` están inicializados; los otros 8 `float` son basura.
- La onda calculada (`i = 60 + Amplitud*sin(angle)`) **no se guarda** en ninguna parte; solo se envía a la HMI.

Resultado: ≈86 % del archivo son bytes indeterminados. El archivo no es reproducible ni analizable.

### C6. Caudal UART insostenible

`src/Surfer.cpp:55-64`:

```cpp
for(float angle = PI/36; angle < max_rad; angle += theta) {
    float i = 60 + Amplitud*sin(angle);
    Stone_HMI_Series_Push_Set_Value("line_series", "line_series1", i);
    vTaskDelay(1);
}
```

Cada llamada:

1. Crea un `yyjson_mut_doc`.
2. Serializa un JSON de ~100 B.
3. Añade cabecera `ST<` y trailer `>ET` (sin CRC ni `len` en TX).
4. Escribe en `Serial2` a 115200 baudios.

A 115200 8N1 el máximo teórico es ≈11 520 B/s. Con ~106 B por frame, el techo es **≈100 frames/s**, no 1000. `Serial2.write` bloquea cuando el buffer TX se llena, así que el `vTaskDelay(1)` no determina el periodo: el bucle real dura ~10 ms por punto y un barrido de 71 puntos tarda ~0,7 s, no 71 ms.

Además, crear y liberar un documento yyjson por punto genera fragmentación de heap.

**Corrección:** enviar arrays de puntos en un solo comando (la API tiene `Stone_HMI_Set_Data`/`Stone_HMI_Series_Set_Value`), o bajar la tasa y desacoplar el muestreo del envío con un buffer.

---

## 5. Hallazgos altos

### A1. Comandos de setup fuera de la capa de envío

`src/Waver.cpp:104-106` escribe comandos directamente:

```cpp
Serial2.printf("ST<{\"cmd_code\":\"set_row_number\",...}>ET");
```

El formato `ST<...>ET` es el correcto para MCU→HMI: es el mismo que usa `Stone_HMI_Cmd_Send`. No hay dos protocolos; la asimetría es del fabricante. El problema es que estos comandos evitan la capa de envío, no comprueban longitud/resultado y hardcodean `Serial2`. Deben usarse los helpers del fabricante o centralizarse en `Stone_HMI_Cmd_Send`.

### A2. Comparación de botones por prefijo y con resta insegura

`hmi_msg.len` es `uint16_t`. `len - 3` se convierte a `size_t`; con `len = 0`, 1 o 2 el valor es gigantesco y `strncmp` lee fuera de `data[256]`.

Además, el ejemplo oficial del fabricante usa `len - 1`, no `len - 3`. Con `len - 3` la comparación solo cubre un prefijo: `"btn_startX"` también haría match. Funciona por casualidad porque los nombres comparten prefijo.

**Corrección:** validar `len` contra el tamaño del nombre y usar `len == strlen(nombre) + sufijo` o `strncmp` con `min(len, sizeof(nombre))`.

### A3. Array de módulos parcialmente inicializado

`src/Waver.cpp:85-93`:

```cpp
this->modulesPointerQuantity = quantity; // 6
this->modulesPointer = new Module*[quantity];
this->modulesPointer[0] = new Surfer("srf");
```

Los índices 1..5 quedan con punteros indeterminados. `Application::~Application()` (librería) recorre `modulesPointerQuantity` y hace `delete` de cada uno. Hoy no se destruye `waver` (es global y nunca se libera), pero es una bomba de tiempo si se añade un destructor o se cambia el ciclo de vida.

### A4. Nombres de archivo repetidos y sesiones mezcladas

`src/Surfer.cpp:26`:

```cpp
sprintf(filename, "/wavs-%d", random(1, 66666));
```

Nunca se llama a `randomSeed()`. La secuencia de `random()` es la misma en cada arranque, así que los nombres se repiten entre sesiones. Como `Record::start` abre con `FILE_APPEND`, los datos nuevos se añaden a archivos antiguos. Tampoco hay marca de tiempo ni metadatos de sesión.

### A5. Carreras en el control de grabación

`stopRecord` es un `bool` escrito desde la tarea del UART (`handlePush`) y leído desde la tarea `Surfer` sin `volatile`, atómico ni sección crítica. El compilador puede cachear el valor.

Además, `handlePush(1)` llama a `resume()` sin comprobar el estado. Si el botón se pulsa antes de que la tarea llegue a `suspend()`, el `resume()` no hace nada y la tarea se suspende después, quedando bloqueada hasta una segunda pulsación.

### A6. Selección de SD con ambos CS en LOW

`src/Record.cpp:11-12`:

```cpp
digitalWrite(CS_PRIMARY_PIN, LOW);
digitalWrite(CS_SECONDARY_PIN, LOW);
```

Ambas tarjetas quedan seleccionadas antes de `SD.begin()`. En un bus SPI compartido esto puede provocar contención. Lo correcto es dejar en HIGH el CS no usado.

### A7. `openForRead` no actualiza el estado

`Record::openForRead` comprueba `Record::file`, pero no pone `openFile` a `true`. Después, `Record::start` solo mira `openFile` (falso) y abre un segundo archivo sobrescribiendo `Record::file`; el `File` de lectura se pierde sin `close()`.

### A8. La configuración del gráfico se pierde al reiniciar la HMI

`Waver.cpp:48` ignora `HMI_CMD_ACK_SYS_BOOT_CMD`. `Surfer::connect()` se ejecuta una sola vez, desde `initializeModulesPointerArray`, antes de que la HMI esté lista. Si la HMI se reinicia o se conecta después, nadie vuelve a enviar `Set_Data`, `Set_Capacity`, `Set_Max` ni `Set_Symbol`.

**Corrección:** en el ACK de boot, reprogramar la HMI y reiniciar el estado de la vista.

### A9. La capa de envío no informa ni respeta el puerto

`Stone_HMI_Transmit_Data` inicializa `ret = 0` y nunca lo cambia a 1, así que **todas** las funciones `Stone_HMI_*` retornan fallo aunque el envío funcione. Además escribe en `Serial2` directamente, aunque `Waver::beginSerialPort` acepta cualquier `HardwareSerial&`. Si se cambia de puerto, la recepción va al nuevo y el envío sigue en `Serial2`.

---

## 6. Persistencia y integridad de datos

| Aspecto | Estado |
|---|---|
| Formato | `DataBuffer` binario crudo de 400 B, sin cabecera ni versión |
| Integridad | Sin CRC, sin contador de secuencia, sin longitud de registro |
| Metadatos | No se guarda fecha, duración, amplitud ni nombre de sesión |
| Error de escritura | `Record::append` ignora el valor de retorno de `write()` |
| `flush()` | Cada 400 B (~14 veces/s); lento y sin beneficio claro |
| Límite | No se comprueba espacio libre; al llenarse la SD se pierde silenciosamente |
| Lectura | `readNext` lee 40 B; asume que el archivo contiene `Data` consecutivos |
| Concurrencia | `Record` usa miembros estáticos sin mutex; no admite lectura y escritura simultáneas |

Recomendación: cabecera de archivo (`magic`, versión, `sizeof(Data)`, timestamp), registro con CRC o contador, escritura en bloque sin `flush` por registro, y API de lectura que valide el formato.

---

## 7. Concurrencia

| Recurso | Escritores | Lectores | Protección |
|---|---|---|---|
| `hmi_msg` | tarea UART (parser) | tarea UART (`processMessage`) | ninguna; mismo contexto |
| `Uart_RecvTotalBuf` / `Uart_RevTotalLen` | tarea UART | tarea UART | ninguna; mismo contexto |
| `stopRecord` | tarea UART (`handlePush`) | tarea Surfer | ninguna |
| `Record::file` / `openFile` | tarea Surfer | (futuro lector) | ninguna |
| `Serial2` TX | Surfer y tarea UART | — | mutex interno de `HardwareSerial` |
| `modulesPointer` | setup | tarea UART | sin cambios tras setup |

`Serial2.write` está serializado por el driver, así que las tramas no se entremezclan, pero dos tareas pueden competir por el buffer y bloquearse. `stopRecord` y los estáticos de `Record` necesitan `std::atomic`/mutex o una cola de comandos.

---

## 8. Dependencias y reproducibilidad

- `platformio.ini` fija `platform = espressif32` sin versión.
- `lib_deps` apunta a `https://github.com/SmartSolutionsLabs/SmartControllerFirmware` (rama por defecto, sin tag/commit). Un cambio upstream rompe el build.
- `yyjson` está vendorizado (0.10.0), correcto.
- `PSRAM=enable` está modificado en el working tree: el binario actual no corresponde a HEAD.
- No hay `test/`, `env:native`, CI ni análisis estático.
- `Application::beginSerialPort` **no es virtual** en la librería; `Waver` lo oculta. Si se llama a través de `Application*` se usa el parser de líneas del framework, no el binario. Es una trampa de mantenimiento.

---

## 9. Seguridad

- Este build no habilita WiFi, BLE ni OTA de `SmartControllerFirmware`; la superficie de red es nula.
- Los datos de la SD se guardan en claro y sin autenticidad. Si la SD se extrae o manipula, el firmware no lo detecta.
- El parser acepta tramas de hasta 65535 B de longitud declarada sin validación; es un vector de corrupción local (no remoto) pero crítico para la estabilidad.
- No hay watchdog configurado; un bloqueo en `Surfer` o en el parser deja el equipo sin supervisión.

---

## 10. Prioridad de corrección

1. **C1** — límite de `len` en `memcpy` (memoria).
2. **C4** — reinicio de `bufferCharPosition` (memoria).
3. **C2/C3** — compactación y entrega de todas las tramas (protocolo).
4. **C5** — inicializar `DataBuffer` y guardar la señal real (datos).
5. **C6** — enviar lotes o bajar la tasa; medir el caudal real.
6. **A6/A7/A4/A5** — ciclo de vida de SD, sesiones y sincronización.
7. **A8/A9** — reconfiguración tras boot de HMI y capa de envío.
8. **A1/A2/A3** - capa de envío única, validación de botones y array de módulos.
9. Infraestructura: fijar versiones, `env:native`, pruebas y CI.

---

## 11. Plan de pruebas recomendado

### Pruebas nativas (PC)

Extraer a funciones puras, sin cambiar comportamiento, para poder probar con Unity:

- `CRC16_CCITT` con vectores conocidos.
- Parser de tramas: trama completa, trama partida en dos chunks, dos tramas en un chunk, `len` = 0, `len` = 256, `len` = 257, CRC inválido, basura antes del header, byte extra tras la trama.
- Cálculo de `len - 3` y comparación de nombres de botón con `len` mínimo.
- Construcción de la trama de envío: longitud, cabecera, trailer y CRC.
- Serialización de un `DataBuffer` con todos los campos inicializados.
- Cálculo de muestras de la senoide y del índice del barrido.

### Pruebas de integración en hardware

- Enviar 3 tramas de boot separadas 100 ms y comprobar que la configuración se reaplica.
- Pulsar `btn_start` y `btn_stop` 20 veces seguidas; verificar que no hay acciones duplicadas ni pérdidas.
- Reiniciar la HMI en caliente y comprobar que el gráfico se reconfigura.
- Extraer la SD y verificar que cada registro tiene valores coherentes (no `nan`/basura).
- Medir el tiempo real de un barrido y el caudal UART; comparar con 71 ms y 1 kHz.
- Llenar la SD y verificar el comportamiento (error visible, no corrupción).

---

## 12. Comparación resumida con Touch360-HMI

| Criterio | Touch360 | Waver |
|---|---|---|
| Protocolo | JSON crudo sin CRC | TX JSON legado; RX trama con cmd/len/CRC |
| Construcción | `String` concatenado | yyjson |
| Recepción | flag global + buffer simple | parser con CRC (con bugs de buffer) |
| Concurrencia | colas sin mutex | una tarea + callbacks UART |
| Persistencia | Google Sheets | SD binaria (sin metadatos) |
| Madurez | producto con lógica real | prototipo de validación |
| Peor riesgo | bloqueo de 5 s por `getLocalTime` | corrupción de memoria en RX y datos basura en SD |

Conclusión: **adoptar la API de Waver y su parser RX con CRC es correcto**, pero antes hay que corregir la recepción y el almacenamiento; no conviene trasladar esta implementación tal cual a Touch360. El envío MCU→HMI sigue siendo JSON legado y no necesita CRC.
