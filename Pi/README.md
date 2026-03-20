# ps3pi — PS3 Controller Host for Raspberry Pi

A minimal, self-contained PS3 controller Bluetooth host library for Linux / Raspberry Pi.
Supports **DualShock 3** and **PS Move Navigation Controller** over Bluetooth using BlueZ L2CAP sockets.

This is **not** sixad, **not** sixpair — it's a clean, from-scratch implementation using only
BlueZ kernel sockets, ported from a working ESP32 codebase.

## Features

- Callback-based C API — register for connection and input events
- Full DualShock 3 support: buttons, analog sticks, triggers (pressure-sensitive), D-pad, accelerometer, gyroscope, LEDs, rumble
- PS Move Navigation Controller support with automatic detection via Bluetooth device name
- Runtime BD_ADDR change on Raspberry Pi (Broadcom vendor HCI command)
- Single-threaded poll loop — no dependencies beyond libbluetooth and pthreads
- Clean connect/disconnect lifecycle with reconnection support

## Project Layout

```
Pi5/                            ← Linux/Pi port (this is what you build)
├── Makefile
├── include/
│   ├── ps3.h                   ← Public API (types, callbacks, functions)
│   ├── ps3_int.h               ← Internal interface between modules
│   └── ps3_log.h               ← Simple logging macros
├── src/
│   ├── ps3.c                   ← Core logic: commands, callbacks, LED mapping
│   ├── ps3_parser.c            ← HID report parser (buttons, sticks, sensors)
│   ├── ps3_l2cap.c             ← BlueZ L2CAP sockets + accept/poll thread
│   └── ps3_spp.c               ← BlueZ HCI init + RFCOMM/SPP server
└── examples/
    └── main.c                  ← Full-featured demo application

ESP32/                          ← Original ESP-IDF reference implementation
```

## Quick Start

### Prerequisites

```bash
sudo apt install libbluetooth-dev
```

### Build

```bash
cd Pi5
make
```

This produces `libps3.a` (static library) and `example` (demo app).

### Pair the Controller

The PS3 controller needs to know your Pi's Bluetooth address. Two options:

**Option A — Write Pi's address into the controller (recommended):**

Use any sixpair-compatible USB tool to write the Pi's BD_ADDR into the controller.
Find the Pi's address with `hciconfig hci0` or `bluetoothctl show`.

**Option B — Change the Pi's BD_ADDR at runtime:**

Call `ps3SetBluetoothMacAddress()` before `ps3Init()` to set the Pi's BD_ADDR
to match what the controller expects. This uses a Broadcom vendor HCI command
and does not persist across reboots. Requires root.

### Run

```bash
sudo ./example
```

Press the PS button on the controller to connect. Press it again to exit.

### System Configuration

For reliable operation, apply these settings:

**Disable BlueZ input plugin** (prevents BlueZ from grabbing HID connections):
```bash
# Either edit /etc/bluetooth/input.conf:
[General]
UserspaceHID=true

# Or start bluetoothd with:
sudo bluetoothd --noplugin=input
```

**Disable L2CAP ERTM** (can interfere with HID):
```bash
echo 0 | sudo tee /sys/module/bluetooth/parameters/disable_ertm
```

## API Reference

All functions are declared in `ps3.h`.

### Initialization

```c
void ps3Init();                     // Start BT, listen for connections
void ps3Deinit();                   // Stop BT, close sockets and threads
void ps3SetBluetoothMacAddress(const uint8_t *mac);  // Set BD_ADDR (before Init)
```

### Connection State

```c
bool ps3IsConnected();
ps3_controller_type_t ps3GetControllerType();  // ps3_controller_ds3 or ps3_controller_nav
```

### Commands

```c
void ps3Cmd(ps3_cmd_t cmd);        // Send rumble + LED command
void ps3SetLed(uint8_t player);    // Set LED by player number (1-10)
```

### Callbacks

```c
void ps3SetConnectionCallback(ps3_connection_callback_t cb);
void ps3SetEventCallback(ps3_event_callback_t cb);
```

**Connection callback** fires when a controller connects or disconnects:
```c
void on_connect(uint8_t is_connected) {
    if (is_connected) {
        printf("Connected! Type: %s\n",
               ps3GetControllerType() == ps3_controller_nav ? "Nav" : "DS3");
        ps3SetLed(1);
    }
}
```

**Event callback** fires for every HID input report (~100 Hz):
```c
void on_event(ps3_t ps3, ps3_event_t event) {
    if (event.button_down.cross) printf("X pressed\n");
    if (event.button_up.cross)   printf("X released\n");

    // Analog sticks: -128 to +127
    printf("LX=%d LY=%d\n", ps3.analog.stick.lx, ps3.analog.stick.ly);

    // Trigger pressure: 0-255
    printf("L2=%d R2=%d\n", ps3.analog.button.l2, ps3.analog.button.r2);

    // Sensors (DS3 only)
    printf("Accel X=%d Y=%d Z=%d\n",
           ps3.sensor.accelerometer.x,
           ps3.sensor.accelerometer.y,
           ps3.sensor.accelerometer.z);
}
```

### Data Structures

| Struct | Contents |
|--------|----------|
| `ps3_t` | Full controller state: buttons, analog, status, sensors, controller type |
| `ps3_event_t` | Delta events: button_down, button_up, analog_changed |
| `ps3_cmd_t` | Output command: rumble durations/intensities, LED flags |

### Rumble Example

```c
ps3_cmd_t cmd = {0};
cmd.rumble_left_duration = 255;
cmd.rumble_left_intensity = 255;  // Strong motor
cmd.rumble_right_duration = 255;
cmd.rumble_right_intensity = 1;   // Weak motor (on/off only)
ps3Cmd(cmd);
```

## Supported Controllers

| Controller | VID:PID | BT Name | Status |
|-----------|---------|---------|--------|
| DualShock 3 (SIXAXIS) | 054C:0268 | PLAYSTATION(R)3 Controller | Full support |
| PS Move Navigation | 054C:042F | Navigation Controller | Full support |

The Navigation Controller is automatically detected via its Bluetooth device name
at connection time. Absent hardware (right stick, R1/R2, triangle, square, rumble motors,
accelerometer, gyroscope) reports neutral/zero values.

## Permissions

L2CAP PSMs below 0x1001 and HCI vendor commands require elevated privileges:

```bash
# Option 1: Run as root
sudo ./example

# Option 2: Set capabilities (not sufficient for BD_ADDR change)
sudo setcap 'cap_net_raw,cap_net_admin,cap_net_bind_service+eip' ./example
```

## Architecture

```
┌─────────────────────────────────────────────────────┐
│                    Application                       │
│  ps3SetEventCallback() / ps3SetConnectionCallback() │
└──────────────┬──────────────────────────┬───────────┘
               │                          │
       ┌───────▼───────┐          ┌───────▼───────┐
       │    ps3.c       │          │ ps3_parser.c  │
       │ Commands/API   │◄─────────│ HID parsing   │
       │ LEDs, Rumble   │          │ Event diffing  │
       └───────┬───────┘          └───────────────┘
               │
       ┌───────▼───────┐
       │ ps3_l2cap.c   │  BlueZ L2CAP sockets
       │ L2CAP HID I/O │  accept/poll thread
       └───────┬───────┘
               │
       ┌───────▼───────┐
       │  ps3_spp.c    │  BlueZ HCI init
       │ BT init + SPP │  RFCOMM listener
       └───────────────┘
```

## Threading

The library spawns one background thread for the Bluetooth accept/poll loop.
Callbacks fire from this thread context. If your application needs thread safety,
synchronize in your callback handlers.

## Ported From

This is a Linux port of [jvpernis/esp32-ps3](https://github.com/jvpernis/esp32-ps3),
an ESP32/ESP-IDF library for PS3 controller support. The public API (`ps3.h`) and
parser logic are preserved; the Bluetooth transport layer was rewritten from scratch
for BlueZ.

## License

MIT License — see [LICENSE](LICENSE).
