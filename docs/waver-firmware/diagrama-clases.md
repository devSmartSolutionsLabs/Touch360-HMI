# Diagrama de clases — waver-firmware

> Generado a partir de `dev-change-microcontroller` @ `64cfc6a` (2025-03-11) el 2026-11-28.
> Refleja el código tal como está, incluidos los módulos vacíos y los defectos conocidos (ver `auditoria-2026-11-28.md`).

## Diagrama

```mermaid
classDiagram
    direction LR

    namespace Project {
        class Waver {
            +processMessage(message, length, printable)
            +initializeModulesPointerArray(quantity)
            +beginSerialPort(serial, baud, config, rxPin, txPin)
        }

        class Surfer {
            -Motor motor
            -Screen screen
            -bool stopRecord
            +connect(data)
            +run(data)
            +handlePush(mode)
            +handleDistance()
            +store()
        }

        class Motor {
            +connect(data)
            +run(data)
        }

        class Sensor {
            -Surfer surfer
            +connect(data)
            +run(data)
        }

        class Record {
            <<static>>
            -File file$
            -bool openFile$
            -File directory$
            +init(primary) bool$
            +start(fileName) bool$
            +append(data)$
            +finalize()$
            +openForRead(fileName) bool$
            +readNext(data) bool$
            +closeRead()$
            +initList(ruta)$
            +listNextFile()$
        }

        class Data {
            <<struct>>
            +float read0
            +float read1
            +float read2
            +float read3
            +float read4
            +float read5
            +float read6
            +float read7
            +float read8
            +float read9
        }

        class DataBuffer {
            <<struct>>
            +Data data1
            +Data data2
            +Data data3
            +Data data4
            +Data data5
            +Data data6
            +Data data7
            +Data data8
            +Data data9
            +Data data10
        }

        class Screen {
            <<enumeration>>
            PLOTTER
            SETTINGS
            HISTORY
            CREDITS
        }
    }

    namespace SmartControllerFirmware {
        class Application {
            <<abstract>>
            #Module modulesPointer
            #size_t modulesPointerQuantity
            +beginSerialPort(serial, baud, config, rxPin, txPin)
            +processMessage(message, length, printable)*
            +initializeModulesPointerArray(quantity)*
            +~Application()
        }

        class Module {
            <<abstract>>
            #bool connectedStatus
            #unsigned int remainingAttempts
            +connect(data)*
            +run(data)*
            +testReset()
            +isConnected() bool
        }

        class Thread {
            <<abstract>>
            #TaskHandle_t taskHandler
            #int taskCore
            #const char* name
            #TickType_t iterationDelay
            +start()
            +suspend()
            +resume()
            +kill()
            +run(data)*
        }
    }

    namespace STONE_API {
        class HMI_ProtocolMsg {
            <<struct>>
            +uint16_t cmd
            +uint16_t len
            +uint8_t data
            +uint16_t crc
        }

        class HMI_WidgetInfo {
            <<struct>>
            +uint16_t cmd
            +uint16_t len
            +uint8_t widget_name
            +uint8_t text
            +uint32_t value_uint
            +int value_int
            +float value_float
        }

        class Stone_HMI_Recv {
            <<library>>
            +CRC16_CCITT(buf, len) uint16_t
            +Uart_HMI_Data_Analysis(rev, size) uint8_t
        }

        class Stone_HMI_Send {
            <<library>>
            +Stone_HMI_Cmd_Send(json_buf) char
            +Stone_HMI_Transmit_Data(cmd_buf, json_buf, json_len) char
        }

        class Stone_HMI_CmdWidget {
            <<library>>
            +Stone_HMI_Open_Win(win_name) char
            +Stone_HMI_Set_Data(widget_type, widget_name, value) char
            +Stone_HMI_Set_Capacity(widget_type, widget_name, capacity) char
            +Stone_HMI_Set_Max(widget_type, widget_name, value) char
            +Stone_HMI_Set_Symbol(widget_name, enable) char
            +Stone_HMI_Series_Push_Set_Value(widget_type, widget_name, value) char
            +Stone_HMI_Set_Text(widget_type, widget_name, text) char
        }

        class Stone_HMI_CmdSystem {
            <<library>>
        }

        class Stone_HMI_CmdGeneral {
            <<library>>
        }
    }

    namespace External {
        class HardwareSerial {
            <<external>>
            +setRxBufferSize(size)
            +begin(baud, config, rxPin, txPin)
            +onReceive(callback)
            +available() int
            +read() int
            +write(buffer) size_t
            +printf(format, args)
            +flush()
        }

        class SDClass {
            <<external>>
            +begin(csPin) bool
            +open(path, mode) File
        }

        class File {
            <<external>>
            +write(data, size) size_t
            +read(data, size) size_t
            +close()
            +name() const char*
            +size() size_t
            +isDirectory() bool
            +openNextFile() File
        }

        class YYJSON {
            <<external>>
            +yyjson_mut_doc_new(allocator)
            +yyjson_mut_obj(doc)
            +yyjson_mut_obj_add_str(doc, obj, key, value)
            +yyjson_mut_obj_add_real(doc, obj, key, value)
            +yyjson_mut_write(doc, flags, len)
            +yyjson_mut_doc_free(doc)
        }
    }

    Application <|-- Waver
    Thread <|-- Module
    Module <|-- Surfer
    Module <|-- Motor
    Module <|-- Sensor

    Waver o-- "*" Module : modulesPointer
    Waver --> "1" Surfer : modulesPointer[0]
    Surfer --> "0..1" Motor : motor
    Surfer --> "1" Screen : screen
    Sensor --> "0..1" Surfer : surfer

    Surfer ..> Record : append / finalize
    Surfer ..> DataBuffer : construye
    Record ..> DataBuffer : escribe
    Record ..> Data : lee
    DataBuffer "1" *-- "10" Data
    Record ..> SDClass : init
    Record --> "0..1" File : file / directory

    Waver ..> Stone_HMI_Recv : Uart_HMI_Data_Analysis
    Waver ..> Stone_HMI_CmdWidget : Open_Win
    Waver ..> HardwareSerial : Serial2 (setup)
    Stone_HMI_Recv ..> HMI_ProtocolMsg : llena hmi_msg
    Surfer ..> Stone_HMI_CmdWidget : Set_Data / Set_Capacity / Series_Push
    Stone_HMI_CmdWidget ..> Stone_HMI_Send : Stone_HMI_Cmd_Send
    Stone_HMI_CmdWidget ..> YYJSON : construye JSON
    Stone_HMI_Send ..> HardwareSerial : Serial2
    Waver ..> HMI_ProtocolMsg : hmi_msg (global)

    note for Waver "beginSerialPort oculta el método NO virtual de Application: usa un parser binario propio. modulesPointer reserva 6 y solo inicializa [0]."
    note for Surfer "motor y screen no se inicializan; handleDistance() y store() están vacíos. stopRecord se comparte con la tarea UART sin sincronización."
    note for Record "Todos los métodos son estáticos y no hay mutex. openForRead no marca openFile; ambos CS se ponen en LOW en init()."
    note for HMI_ProtocolMsg "Instancia global hmi_msg con data[256]. El parser no valida len antes del memcpy; ver C1."
    note for HMI_WidgetInfo "Definido por la API pero no utilizado por el proyecto."
    note for DataBuffer "Se escriben 400 B en SD; la mayoría de los campos quedan sin inicializar en Surfer::run (C5)."
```

## Protocolo STONE V2.1 (asimétrico)

MCU → HMI: JSON legado, sin `cmd`, `len` ni CRC (lo que implementa `Stone_HMI_Cmd_Send`).

```text
+------+----------------+------+
| 'S'  |  JSON payload  | >ET  |
| 'T'  |                |      |
| '<'  |                |      |
+------+----------------+------+
```

HMI → MCU: trama con `cmd`, `len` y CRC.

```text
+------+-----------+-----------+----------------+------+-------------+
| 'S'  |  cmd      |   len     |  JSON payload  | >ET  |  CRC16      |
| 'T'  | 2 B BE    | 2 B BE    |  len bytes     | 3 B  |  2 B        |
| '<'  |           |           |                |      | CCITT       |
+------+-----------+-----------+----------------+------+-------------+
       0..2        3..4        5..6             7..   len+7..     len+10..
```

- `cmd`: código HMI (`HMI_CMD_ACK_BUTTON_SYS`, `HMI_CMD_ACK_BUTTON_USER`, etc.).
- `len`: longitud del payload JSON; el parser **no** la limita a `HMI_MAX_DATA_LEN` (256).
- CRC calculado sobre `ST<` + cmd + len + payload + `>ET` (excluye el propio CRC).
- No existe CRC en el sentido MCU→HMI; por eso el envío no lo añade.

## Responsabilidades

| Clase | Responsabilidad | Tarea / core | Notas |
|---|---|---|---|
| `Waver` | Punto de entrada; parser UART y despacho de comandos | callback UART | Oculta `Application::beginSerialPort` (no virtual) |
| `Application` | Ciclo de vida y array de módulos | — | Dependencia Git; `processMessage` puro virtual |
| `Module` | Base de módulos conectables | — | `connectedStatus` sin inicializar |
| `Thread` | Tarea FreeRTOS con `start/suspend/resume/kill` | — | Stack de 25 000 B; `kill()` no se usa |
| `Surfer` | Genera la onda, la envía a la HMI y graba en SD | `srf`, core 1 | `motor`/`screen` sin uso; `handlePush` desde UART |
| `Motor` | Stub de motor | — | `connect()` y `run()` vacíos; nunca se instancia |
| `Sensor` | Stub de sensor | — | `surfer` sin inicializar; nunca se instancia |
| `Record` | Persistencia binaria en SD | tarea Surfer | Métodos estáticos; sin mutex |
| `Data` | 10 canales `float` | — | 40 B; sin timestamp |
| `DataBuffer` | 10 registros `Data` | — | 400 B; mayoría sin inicializar al escribir |
| `Screen` | Página actual de la UI | — | Declarado; no se usa |
| `HMI_ProtocolMsg` | Trama recibida normalizada | — | Global `hmi_msg`; `data[256]` |
| `Stone_HMI_Recv` | Parser y CRC | callback UART | Bugs C1/C2/C3/M1 |
| `Stone_HMI_Send` | Enmarcado y escritura UART | Surfer/UART | Retorno siempre 0; `Serial2` hardcodeado |
| `Stone_HMI_CmdWidget` | Helpers de widgets y series | Surfer | Usa yyjson; `Series_Push` rechaza negativos |

## Relaciones

| Origen | Destino | Tipo | Evidencia |
|---|---|---|---|
| `Waver` | `Application` | herencia | `include/Waver.hpp:6` |
| `Module` | `Thread` | herencia | `Module.hpp` (librería) |
| `Surfer` | `Module` | herencia | `include/Surfer.hpp:9` |
| `Motor` | `Module` | herencia | `include/Motor.hpp:6` |
| `Sensor` | `Module` | herencia | `include/Sensor.hpp:8` |
| `Waver` | `Module` | agregación `*` | `src/Waver.cpp:88` |
| `Waver` | `Surfer` | asociación 1→1 | `src/Waver.cpp:90` |
| `Surfer` | `Motor` | asociación 0..1 | `include/Surfer.hpp:11` (sin inicializar) |
| `Surfer` | `Screen` | composición | `include/Surfer.hpp:13` |
| `Sensor` | `Surfer` | asociación 0..1 | `include/Sensor.hpp:10` (sin inicializar) |
| `Surfer` | `Record` | dependencia | `src/Surfer.cpp:22,27,68,70` |
| `Surfer` | `DataBuffer` | dependencia | `src/Surfer.cpp:33-47` |
| `Record` | `DataBuffer` | dependencia | `src/Record.cpp:41-44` |
| `Record` | `Data` | dependencia | `src/Record.cpp:82-88` |
| `DataBuffer` | `Data` | composición 1→10 | `include/Data.hpp:17-28` |
| `Record` | `SDClass` / `File` | dependencia | `src/Record.cpp:14,28,70` |
| `Waver` | `Stone_HMI_Recv` | dependencia | `src/Waver.cpp:23,31` |
| `Waver` | `Stone_HMI_CmdWidget` | dependencia | `src/Waver.cpp:54-70` |
| `Waver` | `HMI_ProtocolMsg` | dependencia (global) | `src/Waver.cpp:6` |
| `Surfer` | `Stone_HMI_CmdWidget` | dependencia | `src/Surfer.cpp:10-13,62,66` |
| `Stone_HMI_CmdWidget` | `Stone_HMI_Send` | dependencia | `Stone_HMI_CmdWidget.cpp:134` |
| `Stone_HMI_CmdWidget` | `YYJSON` | dependencia | `Stone_HMI_CmdWidget.cpp:118-129` |
| `Stone_HMI_Send` | `HardwareSerial` | dependencia | `Stone_HMI_Send.cpp:109` |
| `Stone_HMI_Recv` | `HMI_ProtocolMsg` | dependencia | `Stone_HMI_Recv.cpp:126-129` |

## Observaciones

- La API STONE es **C**, no C++: `Stone_HMI_Recv`, `Stone_HMI_Send` y `Stone_HMI_Cmd*` se representan como componentes `<<library>>` y no como clases con estado.
- `HMI_WidgetInfo` está declarado en `Stone_HMI_Define.h` pero no se usa en el proyecto.
- `Motor`, `Sensor`, `Screen`, `handleDistance()` y `store()` son código muerto o stubs; el diagrama los conserva porque existen en los headers.
- `Application::beginSerialPort` no es virtual; el parser binario de `Waver` solo se ejecuta si se llama a través de `Waver*`. Es una dependencia frágil del tipo estático.
- `Stone_HMI_Send` escribe en `Serial2` directamente, por lo que el puerto recibido por `beginSerialPort` no se respeta en el envío.
- Los hallazgos C1–C6 y A1–A9 están detallados en `auditoria-2026-11-28.md`; el diagrama no los corrige, solo los refleja.
