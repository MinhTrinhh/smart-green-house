# Greenhouse IoT Controller

This project connects an ESP32 DevKit, an ESP32-S3, and a Python laptop gateway
to Core IoT. The DevKit reads the DHT11 and controls the fan relay and vent
servo. The S3 hosts a local control page and HTTP API, and exchanges commands
and telemetry with the DevKit over ESP-NOW. The laptop gateway reads the S3 API
and forwards telemetry and commands to Core IoT.

The fan and vent can be controlled independently. A fan command preserves the
vent angle, and a vent command preserves the fan state. The firmware does not
choose AUTO or MANUAL mode. Core IoT automation is configured in the Core IoT
Rule Chain; local S3 and gateway controls remain available when Core IoT is
offline.

## Hardware and wiring

The ESP32-S3 has no sensors or actuators connected. Both ESP boards need USB
power. The default DevKit GPIO assignments are:

| DevKit signal | GPIO | Connect to |
| --- | ---: | --- |
| DHT11 data | 4 | DHT11 data pin; a bare sensor needs the appropriate pull-up. |
| Fan control | 26 | Relay module control input (`IN`), or a motor-driver logic input. |
| Vent servo signal | 18 | Servo signal input. |

### Low-voltage DC fan through a relay

This wiring applies only to a low-voltage DC fan with a DC adapter. Confirm the
relay contact ratings and adapter/fan voltage and current ratings first. With
both supplies unplugged, wire the relay's **contact side** like this:

```text
DC adapter +  ─── COM   relay   NO ─── Fan +
DC adapter −  ──────────────────────── Fan −
                                      NC unused
```

COM and NO keep the fan off when the relay is not energized. Do not connect the
fan's supply voltage to an ESP32 GPIO or to the relay's `IN` pin.

Wire the relay's **control/input side** according to the exact relay module's
labels and documentation. GPIO 26 goes to `IN`. Connect the input-side supply
and ground only as that module specifies. Relay boards differ: some have an
opto-isolator and a separate coil supply or a `VCC`/`JD-VCC` jumper. Do not
assume that the motor adapter can power the relay module, and do not assume
whether ESP32 GND should connect to relay GND for an isolated input. Check the
module model/datasheet before powering it. Set `FAN_ACTIVE_HIGH` in the DevKit
configuration to match whether the relay input is triggered by HIGH or LOW.

Power the servo from a supply that meets its rating, not from an ESP32 GPIO.
Connect servo ground to DevKit ground unless the servo interface is explicitly
isolated. Check the servo's mechanical range and linkage before moving it
through the firmware's default 0–90 degree range. Use a suitable motor driver
for loads whose voltage/current or inductive behavior exceeds the relay or
driver ratings.

> **Mains warning:** The diagram above is for low-voltage DC only. Do not use it
> to wire mains AC. Mains wiring can cause serious injury; have a qualified
> person inspect and wire any mains-powered load in an enclosed, mains-rated
> setup.

## Configure and pair the ESP boards

Create private `config.h` files at `esp-devkit/include/config.h` and
`esp-s3/include/config.h` using the configuration header structure expected by
each firmware project. These files are ignored by Git; do not commit Wi-Fi
passwords or device credentials. Configure the actual GPIO wiring, the S3 AP
password, router SSID/password, and ESP-NOW channel. Both boards default to
channel 6; use the same fixed 2.4 GHz router channel because the S3 AP follows
the router channel when connected.

1. Initially set the peer MAC arrays to all zeroes and flash both boards.
2. Open each serial monitor at **115200 baud**. The DevKit prints its STA MAC;
   the S3 prints its SoftAP MAC. The boards can print their MACs before pairing.
3. Put the S3 SoftAP MAC in the DevKit's `S3_AP_MAC` array. Put the DevKit STA
   MAC in the S3's `DEVKIT_STA_MAC` array. Use six bytes, for example
   `{0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF}`.
4. Flash both boards again. The serial logs should say `ESP-NOW initialized`
   and `ESP-NOW peer added`. The S3 should then print `ESP-NOW RX: valid STATE`
   periodically when it receives DevKit telemetry.

Build, upload, and open a serial monitor from the project root with PlatformIO:

```sh
pio run -d esp-devkit
pio run -d esp-s3
pio run -d esp-devkit -t upload -p PORT
pio run -d esp-s3 -t upload -p PORT
pio device monitor -b 115200 -p PORT
```

Use the correct serial port for each board. The DevKit sends state about every
2 seconds. The S3 returns HTTP 503 if it has not received recent state. Check
both serial logs for peer setup errors, ESP-NOW receive logs, and channel
mismatches when troubleshooting.

## Use the S3 local control page

When the S3 joins the configured router, its serial monitor prints its
router-side IP. Open `http://<S3-router-IP>/` from a device on the same
network. The S3 also hosts its own Wi-Fi access point (default name
`Greenhouse-Local`); if the router is unavailable, connect to that AP and open
<http://192.168.4.1/>. Set a unique AP password in the S3 configuration.

The S3 page can read telemetry and send fan/vent commands directly. It works
without the laptop gateway and Core IoT, provided the ESP-NOW link to the DevKit
is healthy. The on-device HTTP API is intended for a trusted local network;
add authentication before exposing it to untrusted users.

## Run the local gateway

Requires Python 3.10 or newer. From the `local-gateway` directory:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
```

Create or edit `local-gateway/.env`:

```env
S3_BASE_URL=http://<S3-router-IP>
POLL_INTERVAL_SECONDS=5
COREIOT_HOST=app.coreiot.io
COREIOT_PORT=1883
COREIOT_TLS=false
COREIOT_GATEWAY_TOKEN=<your-Core-IoT-gateway-token>
COREIOT_DEVICE_NAME=GreenHouse_1
```

Replace the S3 address with the router-side IP printed by the S3. If the laptop
is connected directly to the S3 AP, use `S3_BASE_URL=http://192.168.4.1`
instead. Restart the gateway after changing `.env`.

Run it from `local-gateway`:

```sh
.venv/bin/python gateway.py
```

Open <http://127.0.0.1:8000/> on the same computer. Stop the gateway with
`Ctrl+C`. If `S3_BASE_URL` is `mock` or omitted, the gateway uses simulated
readings rather than the hardware. The Python gateway pulls state from the S3
HTTP API; it serves its own local page and sends telemetry/commands to Core IoT
when `COREIOT_GATEWAY_TOKEN` is set. The default listener is local to the
computer (`127.0.0.1`).

If the router is down, the laptop must join the S3 AP to keep using the laptop
gateway. A single Wi-Fi adapter normally cannot stay connected to both the
router and S3 AP at once, and the gateway does not automate this network switch.

## Core IoT behavior

Core IoT owns automatic operation. Configure a device mode attribute (for
example, `mode` with `AUTO` and `MANUAL`) and a Rule Chain. In `AUTO`, the Rule
Chain evaluates telemetry and sends `setFan` or `setVent` RPCs. In `MANUAL`, it
sends no automatic actuator commands. Dashboard controls may send those RPCs
in either mode. While Core IoT `AUTO` is active, a later rule evaluation may
override a local manual command; use Core IoT `MANUAL` to suspend automation.
There is no firmware manual timeout.

When Core IoT is offline, cloud control and automatic decisions are unavailable
but local manual control through the S3 page or laptop gateway remains
available. The S3 and gateway retain the last valid temperature/humidity values
when the sensor reports a failure; the firmware takes no autonomous
sensor-failure action. Fan and vent state shown by the UI is the state confirmed
by the firmware; there is no fan tachometer or physical vent-position sensor.

## Firmware overview and first checks

The DevKit's FreeRTOS tasks poll the DHT11 every 2.5 seconds, control the fan
and servo, process commands, and send ESP-NOW packets. The S3 runs radio,
gateway-bridge, web-server, and router-monitor tasks. Radio callbacks validate
and queue packets; the bridge matches command acknowledgements and prepares
state for its HTTP API. The two copies of
`greenhouse_protocol.h` (`esp-devkit/include/` and `esp-s3/include/`) must stay
in sync.

Before enabling actuator power, check DHT11 readings and the pin mapping. Then
confirm the S3 page shows live readings, test the fan and vent separately, and
verify the DevKit serial monitor reports the expected command and state. Test
local control with the laptop, router, and Core IoT disconnected to confirm
the S3 page still works. Reconnect each service and confirm its behavior.

The private board configurations, Python virtual environment, local gateway
database, and PlatformIO build outputs are local files and should not be
committed.
