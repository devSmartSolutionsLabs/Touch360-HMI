# Diagrama de clases — Touch360-HMI

> Generado a partir del commit `5d5153c` (2024-07-26) el 2026-11-28. Mantenido por el agente `diagrama-clases`.
> Basado únicamente en `paper-control/include/` y `paper-control/src/`. Los tipos de `.gitignore` se muestran como externos.

## Diagrama

```mermaid
classDiagram
    direction LR

    class Thread {
        <<abstract>>
        #TaskHandle_t taskHandler
        #int taskCore
        #int taskPriority
        #const char* name
        #Control* control
        +Thread(name, taskCore)
        +start()
        +stop()
        +run(void* data)*
        +parseIncome(void* data)*
        +runTask(void* data)$
    }

    class Control {
        <<singleton>>
        #Control* control$
        #Roll rolls[3]
        #Preferences preferences
        -DisplayStatus displayStatus
        +View view
        +Queue~String~ messagesQueue
        +Queue~Gloog~ gloogerQueue
        +getInstance() Control$
        +setDisplaySending()
        +setDisplayReceiving()
        +getDisplayStatus() DisplayStatus
        +setRollQuantity(typeIndex, position, value)
        +getRollQuantity(typeIndex) unsigned int
        +setRollName(typeIndex, name)
        +getRollName(typeIndex) String
        +saveMaxVelocity(maxVelocity)
        +getMaxVelocity() int
        +setNetworkPassword(password)
        +setNetworkSsid(ssid)
        +addGloog(event, status, data)
    }

    class Motor {
        <<task>>
        #Motor* motor$
        #Commodity paperUpStatus
        #Commodity paperDownStatus
        #volatile int maxAngularVelocity
        #volatile int angularVelocity
        #unsigned int maxSpinsQuantity
        #volatile unsigned int currentSpinsQuantity
        #volatile Status status
        +esp_timer_handle_t secondHandTimer
        +getInstance() Motor$
        +run(void* data)
        +parseIncome(void* data)
        +setMaxSpinsQuantity(value)
        +resetCurrentSpinsQuantity()
        +getAngularVelocity() int
        +getMaxSpinsQuantity() unsigned int
        +getCurrentSpinsQuantity() unsigned int
        +incrementCurrentSpinsQuantity()
        +incrementAngularVelocity() int
        +decrementAngularVelocity() int
        +setMaxAngularVelocity(value)
        +getMaxAngularVelocity() int
        +halt(status)
        +stop()
        +toggleStatus()
        +getStatus() Status
        +getPaperUpStatus() Commodity
        +getPaperDownStatus() Commodity
    }

    class Display {
        <<task>>
        +Display(name)
        +run(void* data)
        +parseIncome(void* data)
    }

    class Watcher {
        <<task>>
        +Watcher(name)
        +run(void* data)
        +parseIncome(void* data)
    }

    class Glooger {
        <<task>>
        +Glooger(name)
        +run(void* data)
        +parseIncome(void* data)
    }

    class Network {
        <<singleton>>
        #Network* network$
        #uint32_t remainingAttempts$
        +AsyncWebServer server
        +String SSID$
        +String PASSWORD$
        +getInstance() Network$
        +onConnected(event, info)$
        +onAddressed(event, info)$
        +onDisconnected(event, info)$
        +connect()
    }

    class Roll {
        <<struct>>
        +unsigned int maxSpinsQuantity
        +Queue~uint~ history
        +String name
        +Preferences preferences
    }

    class Gloog {
        <<struct>>
        +GloogerEvent type
        +time_t unixtime
        +Status status
        +unsigned int data
    }

    class GloogerEvent {
        <<enumeration>>
        LOG
        STOCK
    }

    class Status {
        <<enumeration>>
        OFF
        TEST
        RUNNING
        RUNNING_WITH_BREAK
        PAUSED
        PAUSED_BY_ERROR
        HALTED
        FINISHED
        ON
        RUNNING_AFTER_PAUSED
    }

    class Commodity {
        <<enumeration>>
        PRESENT
        MISSING
        CUT
    }

    class DisplayStatus {
        <<enumeration>>
        SENDING
        RECEIVING
    }

    class View {
        <<enumeration>>
        HOME
        CONFIGURATION
        HISTORY
        CREDITS
    }

    class Queue~T~ {
        <<external>>
        +push(item) bool
        +pop() T
        +count() int
    }

    class Preferences {
        <<external>>
        +begin(namespace, readOnly)
        +getUInt(key, default) unsigned int
        +getString(key, default) String
        +getInt(key, default) int
        +putUInt(key, value) size_t
        +putString(key, value) size_t
        +putInt(key, value) size_t
    }

    class Adafruit_PCF8574 {
        <<external>>
        +begin(addr, wire) bool
        +pinMode(pin, mode)
        +digitalRead(pin) bool
        +digitalWrite(pin, value)
    }

    class Adafruit_PWMServoDriver {
        <<external>>
        +begin()
        +setPin(pin, value)
        +setOscillatorFrequency(freq)
        +setPWMFreq(freq)
    }

    class STONE {
        <<external>>
        +serial_receive()
        +_stone_recive_free(ptr)
        +STONER
    }

    class GSheet {
        <<external>>
        +begin(email, projectId, key)
        +ready() bool
        +loop()
        +values
    }

    class FirebaseJson {
        <<external>>
        +add(key, value)
        +set(path, value)
        +clear()
        +toString(stream, pretty)
    }

    class ElegantOTA {
        <<external>>
        +begin(server)
        +setAutoReboot(enabled)
        +onStart(callback)
        +onProgress(callback)
        +onEnd(callback)
    }

    Thread <|-- Motor
    Thread <|-- Display
    Thread <|-- Watcher
    Thread <|-- Glooger

    Thread "1" --> "1" Control : control

    Control "1" *-- "3" Roll : rolls
    Control "1" *-- "1" Queue : messagesQueue
    Control "1" *-- "1" Queue : gloogerQueue
    Control "1" *-- "1" Preferences : preferences
    Control --> DisplayStatus : displayStatus
    Control --> View : view
    Control ..> Network : getInstance()->connect()
    Control ..> Roll : configura

    Roll "1" *-- "1" Queue : history
    Roll "1" *-- "1" Preferences : preferences

    Gloog --> GloogerEvent
    Gloog --> Status

    Motor --> Status : status
    Motor --> Commodity : paperUpStatus / paperDownStatus
    Motor ..> Control : addGloog() / messagesQueue
    Motor ..> Adafruit_PCF8574 : sensores y botones
    Motor ..> Adafruit_PWMServoDriver : PWM pin 7
    Motor ..> Control : segundo plano (timer)

    Display ..> Control : colas / configuración
    Display ..> Motor : getInstance()
    Display ..> STONE : Serial2
    Display ..> Motor : toggleStatus() / halt()

    Watcher ..> Motor : getInstance()
    Watcher ..> Control : messagesQueue

    Glooger ..> Control : gloogerQueue
    Glooger ..> GSheet : append()
    Glooger ..> FirebaseJson : payload

    Network ..> Control : addGloog() en onAddressed
    Network *-- AsyncWebServer : server
    Network ..> ElegantOTA : OTA
    Network --> WiFi : STA

    class AsyncWebServer {
        <<external>>
        +on(path, method, handler)
        +begin()
    }

    class WiFi {
        <<external>>
        +begin(ssid, password)
        +disconnect(erase)
        +onEvent(handler, event)
        +status() wl_status_t
        +localIP() IPAddress
        +mode(mode)
    }
```

## Responsabilidades

| Clase | Responsabilidad | Tarea / core | Notas |
|---|---|---|---|
| `Control` | Estado global, NVS, colas de UI y de logs, credenciales | — | Singleton creado perezosamente; constructor protegido |
| `Thread` | Envoltorio de `xTaskCreatePinnedToCore` y acceso a `Control` | según instancia | `run()`/`parseIncome()` son virtuales puros |
| `Motor` | Máquina de estados del motor y control de hardware | `mtr`, core 0 | Singleton que arranca su tarea en el constructor |
| `Display` | Protocolo STONE por `Serial2`; recibe eventos y despacha comandos | `hmi`, core 0 | Depende de globales de `stone.h` |
| `Watcher` | Refresco periódico de la UI cada 200 ms | `wtc`, core 1 | Solo actúa si `Control::view == HOME` |
| `Glooger` | Envío de eventos a Google Sheets | `ggl`, core 0 | Consume `gloogerQueue` de forma destructiva |
| `Network` | WiFi STA, servidor web y OTA | callbacks WiFi | Singleton; `server` es público |
| `Roll` | Configuración persistente de cada tipo de rollo | — | `history` se declara pero no se usa |
| `Gloog` | Evento de log/stock | — | `unixtime` lo llena `Control::addGloog` |

## Relaciones

| Origen | Destino | Tipo | Evidencia |
|---|---|---|---|
| `Motor` | `Thread` | herencia | `Motor.hpp:24` |
| `Display` | `Thread` | herencia | `Display.hpp:6` |
| `Watcher` | `Thread` | herencia | `Watcher.hpp:6` |
| `Glooger` | `Thread` | herencia | `Glooger.hpp:9` |
| `Thread` | `Control` | asociación 1→1 | `Thread.cpp:4` |
| `Control` | `Roll` | composición 1→3 | `Control.hpp:33`, `Control.cpp:17-24` |
| `Control` | `Network` | dependencia (creación) | `Control.cpp:31` |
| `Control` | `Gloog` | composición vía cola | `Control.cpp:119-134` |
| `Motor` | `Adafruit_PCF8574` | dependencia | `Motor.cpp:195` |
| `Motor` | `Adafruit_PWMServoDriver` | dependencia | `Motor.cpp:182` |
| `Display` | `Motor` | dependencia (singleton) | `Display.cpp:79,87,126` |
| `Watcher` | `Motor` | dependencia (singleton) | `Watcher.cpp:15` |
| `Glooger` | `GSheet` | dependencia | `Glooger.cpp:20-23` |
| `Network` | `ElegantOTA` | dependencia | `Network.cpp:28` |
| `Network` | `Control` | dependencia (evento WiFi) | `Network.cpp:64` |

## Observaciones

- `Control` **no** conoce a `Motor`: la comunicación va de `Display`/`Watcher` hacia `Motor`, y de `Motor` hacia `Control` (colas y logs).
- `Motor::secondHandTimer` (`Motor.hpp:40`) es público y se manipula desde el callback del timer, `toggleStatus`, `stop` y `halt` sin sincronización (ver auditoría `A8`).
- `Roll::history` (`Queue<unsigned int>`) está declarado pero no tiene ningún uso en el código actual.
- Archivos externos no versionados: `stone.h`, `stone_receive*.cpp`, `Queue.h`, `private.hpp`. Su API se dedujo de los usos; no se puede verificar su implementación.
- `Control::DisplayStatus` y `Control::View` se muestran como enums independientes por limitaciones de sintaxis de Mermaid.
- El diagrama refleja el código, incluidos defectos conocidos (por ejemplo, el `previousMotorStatus` que nunca se asigna en `Motor.cpp:252`). No se corrigieron en el modelo.
