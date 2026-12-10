# Smart Greenhouse Monitoring and Ventilation Controller

IoT course project (HCMUT) that monitors greenhouse temperature and humidity and
controls a ventilation fan and a servo-driven vent. Two ESP32 boards talk over
**ESP-NOW**, the ESP32-S3 serves a **local web page**, and an optional **laptop
gateway** keeps history in SQLite and bridges to **Core IoT** (ThingsBoard
MQTT Gateway API) for a cloud dashboard and Rule Chain automation.

| Board / component | Role |
| --- | --- |
| ESP32 DevKit (`esp-devkit/`) | Reads the DHT11, drives the fan and vent servo, reports state |
| ESP32-S3 N16R8 (`esp-s3/`) | ESP-NOW bridge, SoftAP + router Wi-Fi, local web page and JSON API |
| Laptop gateway (`local-gateway/`) | Polls the S3, stores history, local dashboard, Core IoT MQTT bridge |
| Core IoT (cloud) | Dashboard, Rule Chain, RPC commands back to the device |

---

## Contents

- [System architecture](#system-architecture)
- [Repository layout](#repository-layout)
- [Hardware and wiring](#hardware-and-wiring)
- [How it works](#how-it-works)
- [Setup](#setup)
- [HTTP API](#http-api)
- [Core IoT integration](#core-iot-integration)
- [Troubleshooting](#troubleshooting)
- [Building the report](#building-the-report)
- [Known limitations](#known-limitations)

---

## System architecture

```mermaid
flowchart LR
    subgraph Greenhouse["Greenhouse node"]
        DHT["DHT11<br/>temp + humidity"]
        FAN["Fan<br/>via relay / driver"]
        SERVO["Vent servo"]
        DEV["ESP32 DevKit"]
        DHT -- "GPIO 4" --> DEV
        DEV -- "GPIO 26" --> FAN
        DEV -- "GPIO 18 PWM" --> SERVO
    end

    S3["ESP32-S3<br/>bridge + web server"]
    PHONE["Phone / browser<br/>local page"]
    GW["Laptop gateway<br/>FastAPI + SQLite"]
    CLOUD["Core IoT<br/>dashboard + Rule Chain"]

    DEV <-- "ESP-NOW<br/>STATE / COMMAND / ACK" --> S3
    PHONE -- "HTTP :80" --> S3
    GW -- "HTTP poll every 5 s<br/>+ commands" --> S3
    GW <-- "MQTT Gateway API<br/>telemetry + RPC" --> CLOUD
```

Key design points:

- **The DevKit never connects to the Internet.** It only talks ESP-NOW to the S3.
- **Local control works without the laptop or the cloud.** The S3 page talks
  straight to the DevKit through ESP-NOW.
- **State is always "confirmed" state.** The fan/vent values shown everywhere
  come from the DevKit's ACK or STATE packets, not from what was requested.

---

## Repository layout

```text
smart-green-house/
├── esp-devkit/                 # Sensor + actuator node (PlatformIO, Arduino)
│   ├── include/
│   │   ├── greenhouse_protocol.h   # Shared ESP-NOW packet format (keep in sync with esp-s3)
│   │   ├── DeviceEvents.h          # Events queued to the control task
│   │   └── config.h                # YOUR private settings (git-ignored, create it)
│   ├── lib/
│   │   ├── Dht11Sensor/            # DHT11 sampling
│   │   ├── FanDriver/              # Relay / motor-driver output
│   │   ├── VentServo/              # Servo 0..90 degrees
│   │   ├── GreenhouseControl/      # Applies commands, builds STATE/ACK packets
│   │   └── EspNowRadio/            # ESP-NOW send/receive to the S3
│   └── src/main.cpp                # Creates queues and FreeRTOS tasks
├── esp-s3/                     # Bridge + local web server (PlatformIO, Arduino)
│   ├── include/
│   │   ├── greenhouse_protocol.h
│   │   ├── BridgeEvent.h
│   │   ├── page.h                  # Embedded HTML control page
│   │   └── config.h                # YOUR private settings (git-ignored, create it)
│   ├── lib/
│   │   ├── EspNowRadio/            # SoftAP + router Wi-Fi, ESP-NOW peer
│   │   ├── GatewayBridge/          # Latest state cache, command/ACK/retry logic
│   │   └── LocalWeb/               # WebServer: /, /api/state, /api/commands
│   └── src/main.cpp
├── local-gateway/              # Python laptop gateway
│   ├── gateway.py                  # Entry point, polling loop, command routing
│   ├── local_controller.py         # FastAPI routes
│   ├── s3_client.py                # S3 HTTP client, input validation, MockS3
│   ├── storage.py                  # SQLite history + telemetry outbox
│   ├── coreiot.py                  # Core IoT MQTT Gateway API client
│   ├── config.py                   # Settings from .env
│   ├── static/index.html           # Gateway dashboard
│   └── requirements.txt
├── report/                     # LaTeX course report (XeLaTeX)
└── doc/                        # Course template and project announcement
```

---

## Hardware and wiring

| Part | Connection | Notes |
| --- | --- | --- |
| DHT11 data | DevKit **GPIO 4** | 3.3 V supply, pull-up on data (many modules include it) |
| Fan relay / motor driver input | DevKit **GPIO 26** | Logic signal only. Set `FAN_ACTIVE_HIGH` to match the module |
| Vent servo signal | DevKit **GPIO 18** | 50 Hz PWM, 500 to 2400 µs pulse, 0 to 90° |
| Fan and servo power | External supply | **Never** power motors from ESP32 pins. Tie all grounds together |
| ESP32-S3 | USB only | No sensors attached |

```mermaid
flowchart LR
    PSU["External 5 V supply"]
    USB["USB 5 V"]
    DEV["ESP32 DevKit"]
    DHT["DHT11"]
    RELAY["Relay / driver"]
    FAN["DC fan"]
    SERVO["Servo"]

    USB --> DEV
    DEV -- "3V3 + GND" --> DHT
    DHT -- "DATA to GPIO 4" --> DEV
    DEV -- "GPIO 26 logic" --> RELAY
    PSU -- "switched by relay" --> RELAY --> FAN
    PSU -- "5 V + GND" --> SERVO
    DEV -- "GPIO 18 signal" --> SERVO
    PSU -. "common GND" .- DEV
```

---

## How it works

### ESP-NOW protocol

Both boards share `greenhouse_protocol.h`. Every message is one packed
`Packet` struct (well under the 250-byte ESP-NOW limit):

| Field | Meaning |
| --- | --- |
| `magic`, `version` | `0x47524831` ("GRH1") and `1`. Anything else is dropped |
| `type` | `STATE = 1` (periodic), `COMMAND = 2` (S3 → DevKit), `ACK = 3` (DevKit → S3) |
| `id` | Command ID, echoed in the ACK. `0` for periodic STATE |
| `temperature_c`, `humidity_pct` | Last valid DHT11 reading |
| `fan_on`, `vent_angle` | Confirmed actuator state |
| `sensor_ok`, `reading_available` | Whether the last read succeeded / any valid reading exists |
| `operation`, `value` | For COMMAND: `SET_FAN = 1` (0/1) or `SET_VENT = 2` (0 to 90°) |

Each board only accepts packets from the peer MAC configured in its `config.h`.

### Command flow with ACK and retry

```mermaid
sequenceDiagram
    autonumber
    participant U as Browser / Gateway / Core IoT
    participant W as S3 LocalWeb
    participant B as S3 GatewayBridge
    participant D as DevKit GreenhouseControl

    U->>W: POST /api/commands {"method":"setFan","params":{"on":true}}
    W->>W: Validate JSON (≤512 B, setFan bool / setVent 0..90)
    W->>B: COMMAND_REQUEST with new command id
    B->>D: ESP-NOW COMMAND (attempt 1)
    alt ACK within 600 ms
        D->>D: Apply fan / servo
        D-->>B: ESP-NOW ACK (same id + new state)
    else No ACK
        B->>D: Retry (up to 3 attempts total)
        Note over D: A repeated id is ACKed again<br/>but not applied twice
    end
    B-->>W: APPLIED / TIMED_OUT / SEND_FAILED
    W-->>U: 200 {"applied":true,"state":{...}} or 503 / 504
```

### DevKit firmware tasks (FreeRTOS)

```mermaid
flowchart LR
    S["dht11 task<br/>read every 2.5 s"] -- READING --> CQ[("controlQueue")]
    RX["ESP-NOW receive callback"] -- COMMAND_RECEIVED --> CQ
    CQ --> C["control task<br/>apply commands,<br/>STATE every 2 s"]
    C -- "on / off" --> F["fan task"]
    C -- "angle" --> V["servo task"]
    C -- "STATE / ACK<br/>(ACK goes to the front)" --> TQ[("transmitQueue")]
    TQ --> R["radio task<br/>esp_now_send"]
```

### ESP32-S3 firmware tasks

```mermaid
flowchart LR
    RX["ESP-NOW receive callback"] -- RADIO_PACKET --> BQ[("bridgeQueue")]
    WEB["web task<br/>WebServer :80"] -- COMMAND_REQUEST --> BQ
    BQ --> BR["gateway-bridge task<br/>cache state, ACK timeout,<br/>retries"]
    BR -- COMMAND --> TQ[("transmitQueue")] --> RAD["radio task"]
    BR -. "snapshot (state ≤ 7 s old)" .-> WEB
    RT["router task<br/>checks Wi-Fi every 1 s"]
```

The S3 runs **SoftAP and router station mode at the same time** (`WIFI_AP_STA`).
ESP-NOW follows the radio's channel, so the router must be on the same channel
as `ESPNOW_CHANNEL`. The router task prints a warning when they differ.

### Laptop gateway data flow

```mermaid
flowchart TB
    POLL["poll_device()<br/>every POLL_INTERVAL_SECONDS"] -- "GET /api/state" --> S3[("ESP32-S3")]
    POLL --> VAL["validate_state()<br/>finite numbers, 0..100 %, 0..90°"]
    VAL --> DB[("SQLite readings<br/>uploaded = 0")]
    DB --> UI["Gateway dashboard<br/>/api/state, /api/history, /api/health"]
    DB --> UP["CoreIOT upload loop<br/>oldest pending row first"]
    UP -- "v1/gateway/telemetry" --> CLOUD[("Core IoT")]
    UP -- "published OK" --> MARK["mark uploaded = 1"]
    CLOUD -- "v1/gateway/rpc" --> RPC["apply_command()"]
    UI -- "POST /api/commands" --> RPC
    RPC -- "POST /api/commands" --> S3
```

The SQLite table doubles as an **outbox**: readings stay `uploaded = 0` while
the cloud is unreachable and are sent in order, with their original
timestamps, once the MQTT connection is back.

---

## Setup

### 1. Prerequisites

- PlatformIO Core / CLI (or the PlatformIO VS Code extension)
- Python 3.10 or newer (for the gateway)
- USB cables for both boards
- Optional: a Core IoT account with a gateway device and token

### 2. Get the source

```sh
git clone https://github.com/MinhTrinhh/smart-green-house.git
cd smart-green-house
```

### 3. Create the private `config.h` files

`config.h` is git-ignored because it holds passwords and MAC addresses.
Start with zero MAC addresses. You fill them in during pairing (step 5).

`esp-devkit/include/config.h`:

```cpp
#pragma once
#include <stdint.h>

constexpr uint8_t DHT_PIN = 4;
constexpr uint8_t FAN_DRIVER_PIN = 26;   // relay / driver logic input
constexpr bool FAN_ACTIVE_HIGH = true;   // false for active-low relay modules
constexpr uint8_t VENT_SERVO_PIN = 18;
constexpr uint8_t VENT_CLOSED_ANGLE = 0;

constexpr uint8_t ESPNOW_CHANNEL = 6;    // must match the S3 (and its router)
constexpr uint8_t S3_AP_MAC[6] = {0, 0, 0, 0, 0, 0}; // S3 SoftAP MAC
```

`esp-s3/include/config.h`:

```cpp
#pragma once
#include <stdint.h>

constexpr char S3_AP_SSID[] = "GreenHouse-S3";
constexpr char S3_AP_PASSWORD[] = "change-me-123";   // at least 8 characters
constexpr char ROUTER_SSID[] = "";                   // empty = SoftAP only
constexpr char ROUTER_PASSWORD[] = "";

constexpr uint8_t ESPNOW_CHANNEL = 6;
constexpr uint8_t DEVKIT_STA_MAC[6] = {0, 0, 0, 0, 0, 0}; // DevKit STA MAC
```

### 4. Build and flash

From the repository root (replace `PORT` with the board's serial port, for
example `COM5` on Windows or `/dev/ttyUSB0` on Linux):

```sh
pio run -d esp-devkit -t upload -p PORT
pio run -d esp-s3 -t upload -p PORT
pio device monitor -b 115200 -p PORT
```

### 5. Pair the two boards

```mermaid
flowchart TD
    A["Flash both boards with zero MACs"] --> B["Open serial monitors at 115200 baud"]
    B --> C["Copy 'DevKit STA MAC' from the DevKit log"]
    B --> D["Copy 'AP MAC' from the S3 log"]
    C --> E["Put it in esp-s3 config.h as DEVKIT_STA_MAC"]
    D --> F["Put it in esp-devkit config.h as S3_AP_MAC"]
    E --> G["Use the same ESPNOW_CHANNEL on both"]
    F --> G
    G --> H["Flash both boards again"]
    H --> I{"Logs show<br/>'ESP-NOW peer added'<br/>and STATE packets?"}
    I -- yes --> J["Paired"]
    I -- no --> K["See Troubleshooting"]
```

A MAC such as `24:6F:28:AA:BB:CC` is written as
`{0x24, 0x6F, 0x28, 0xAA, 0xBB, 0xCC}`.

### 6. Use the local page

- **Router mode:** open the `Router IP` printed by the S3.
- **SoftAP mode:** join the `S3_AP_SSID` Wi-Fi and open `http://192.168.4.1/`.

Check that readings update, then try the fan and the vent separately.

### 7. Run the laptop gateway (optional)

macOS / Linux:

```sh
cd local-gateway
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
.venv/bin/python gateway.py
```

Windows (PowerShell):

```powershell
cd local-gateway
py -m venv .venv
.venv\Scripts\python -m pip install -r requirements.txt
.venv\Scripts\python gateway.py
```

Then open <http://127.0.0.1:8000/>.

Settings go in `local-gateway/.env` (git-ignored). Real environment variables
override it.

| Variable | Default | Meaning |
| --- | --- | --- |
| `S3_BASE_URL` | `mock` | `http://<S3 IP>` or `http://192.168.4.1`. `mock` simulates the boards |
| `POLL_INTERVAL_SECONDS` | `5` | How often the S3 is polled (minimum 1 s) |
| `COREIOT_GATEWAY_TOKEN` | *(empty)* | Core IoT gateway access token. Empty disables the cloud |
| `COREIOT_HOST` | `app.coreiot.io` | MQTT broker host |
| `COREIOT_PORT` | `1883` | MQTT port |
| `COREIOT_TLS` | `false` | `true` to use TLS (system CA certificates) |
| `COREIOT_DEVICE_NAME` | `GreenHouse_1` | Device name used in the Gateway API |

Example `.env`:

```dotenv
S3_BASE_URL=http://192.168.4.1
POLL_INTERVAL_SECONDS=5
# COREIOT_GATEWAY_TOKEN=your-token-here
```

> **No hardware?** Leave `S3_BASE_URL=mock`. The gateway then generates
> simulated readings and accepts commands, which is enough to try the
> dashboard, history and Core IoT link. History is stored in
> `local-gateway/data/gateway.sqlite3`.

---

## HTTP API

### ESP32-S3 (port 80)

| Method | Path | Response |
| --- | --- | --- |
| `GET` | `/` | Local control page |
| `GET` | `/api/state` | `200` state, or `503` if no STATE in the last 7 s / no valid reading yet |
| `POST` | `/api/commands` | `200` applied, `400` bad JSON, `413` body > 512 B, `422` invalid command, `503` peer/send error, `504` no ACK |

### Laptop gateway (`127.0.0.1:8000`)

| Method | Path | Response |
| --- | --- | --- |
| `GET` | `/` | Gateway dashboard |
| `GET` | `/api/state` | `{device_name, online, simulated, state}` |
| `GET` | `/api/history?limit=100` | Last 1 to 1000 readings, oldest first |
| `GET` | `/api/health` | `{s3_online, coreiot_configured, coreiot_online, pending_uploads}` |
| `POST` | `/api/commands` | `200` applied, `422` invalid command, `503` S3 unavailable |

Commands use the same format everywhere:

```json
{"method": "setFan",  "params": {"on": true}}
{"method": "setVent", "params": {"angle": 45}}
```

State format:

```json
{
  "temperature_c": 28.4,
  "humidity_pct": 64.0,
  "fan_on": true,
  "vent_angle": 45,
  "sensor_ok": true
}
```

Try it from a terminal:

```sh
curl http://127.0.0.1:8000/api/state
curl -X POST http://127.0.0.1:8000/api/commands -H "Content-Type: application/json" -d "{\"method\":\"setVent\",\"params\":{\"angle\":45}}"
```

---

## Core IoT integration

The gateway uses the ThingsBoard **MQTT Gateway API**, so one gateway token
can represent the greenhouse device.

| Topic | Direction | Payload |
| --- | --- | --- |
| `v1/gateway/connect` | gateway → cloud | `{"device": "GreenHouse_1"}` |
| `v1/gateway/telemetry` | gateway → cloud | `{"GreenHouse_1": [{"ts": <ms>, "values": {state}}]}` |
| `v1/gateway/rpc` | cloud → gateway | `{"device": "GreenHouse_1", "data": {"id": 17, "method": "setFan", "params": {"on": true}}}` |
| `v1/gateway/rpc` | gateway → cloud | `{"device": "GreenHouse_1", "id": 17, "data": {"success": true, "state": {...}}}` |

```mermaid
sequenceDiagram
    participant RC as Core IoT Rule Chain / dashboard
    participant G as Laptop gateway
    participant S as ESP32-S3
    participant D as DevKit

    G->>RC: telemetry (temperature, humidity, fan, vent)
    RC->>RC: AUTO mode? compare with thresholds
    RC->>G: RPC setFan / setVent
    G->>S: POST /api/commands
    S->>D: ESP-NOW COMMAND
    D-->>S: ACK + confirmed state
    S-->>G: 200 applied
    G-->>RC: RPC reply {success, state}
```

The dashboard and Rule Chain live in the Core IoT tenant, not in this
repository. Threshold automation (AUTO/MANUAL mode) is done by the Rule Chain.
The firmware itself only applies commands.

---

## Troubleshooting

| Symptom | Likely cause / fix |
| --- | --- |
| S3 log: `Set DEVKIT_STA_MAC in include/config.h` | Pairing not done yet. See step 5 |
| `/api/state` returns 503 "No recent state" | DevKit is off, MACs are wrong, or channels differ |
| `/api/commands` returns 504 | The DevKit received nothing within 3 × 600 ms. Check channel, distance and power |
| S3 log: `Router channel differs from DevKit ESPNOW_CHANNEL` | Set `ESPNOW_CHANNEL` to the router's channel on both boards, or fix the router's channel |
| `DHT11 ERROR: no valid reading` | Check 3.3 V, GND, the data wire on GPIO 4 and the pull-up resistor |
| Fan works inverted | Flip `FAN_ACTIVE_HIGH` |
| Servo jitters or the board resets | Power the servo from an external supply with a common ground |
| Gateway shows `online: false` | Wrong `S3_BASE_URL`, or the laptop is not on the S3's network |
| `pending_uploads` keeps growing | Core IoT token, host or port is wrong, or there is no Internet |

---

## Building the report

The report in `report/` uses `fontspec`, so it must be built with **XeLaTeX**.
`report/.latexmkrc` already selects it:

```sh
cd report
latexmk report.tex
```

The output `report/report.pdf` is git-ignored.

---

## Known limitations

- DHT11 accuracy is limited (±2 °C, ±5 % RH).
- No feedback sensor for fan speed or vent position. The reported state is the
  command the firmware applied, not a measured movement.
- The S3 local API has no authentication. Use it on a trusted network only.
- One sensor/actuator node. The gateway does not switch automatically between
  router and SoftAP networks.
- AI inference, BLE, OTA updates and battery operation are out of scope.

## Authors

- Trịnh Lê Minh
- Ôn Đức Phát

Course: Internet of Things, Faculty of Computer Science and Engineering,
Ho Chi Minh City University of Technology (VNU-HCM).
