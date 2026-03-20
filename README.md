# OpenPS3

Open-source toolkit for using PS3 controllers (DualShock 3 and PS Move Navigation Controller) outside the PlayStation 3. Includes a Bluetooth host library for Raspberry Pi and a USB pairing tool for Windows.

## What's in the box

| Component | Platform | Language | Description |
|-----------|----------|----------|-------------|
| [**Pi/**](Pi/) | Linux / Raspberry Pi | C | Bluetooth host library — connects DS3 and Navigation controllers via BlueZ L2CAP |
| [**sixpair/**](sixpair/) | Windows | C++ | USB pairing tool — reads and writes the Bluetooth host MAC on connected controllers |

## How PS3 controller pairing works

PS3 controllers don't use standard Bluetooth pairing. Instead, they store a host MAC address in flash memory (written over USB), and on every PS button press they initiate a Bluetooth connection to that stored address. This project provides both halves of that workflow:

1. **sixpair** writes your host's Bluetooth MAC into the controller over USB
2. **Pi library** accepts the incoming Bluetooth connection and provides parsed input data via callbacks

## Quick start

### 1. Pair the controller (Windows)

Connect the controller via USB cable, then use sixpair to write your Raspberry Pi's Bluetooth MAC:

```powershell
# Find your Pi's BT address first (on the Pi):
#   hciconfig hci0 | grep "BD Address"

sixpair.exe AA:BB:CC:DD:EE:FF
```

See [sixpair/README.md](sixpair/README.md) for build instructions and details.

### 2. Run on the Pi

```bash
# Install dependencies
sudo apt install libbluetooth-dev

# Build
cd Pi
make

# Run (requires root for raw Bluetooth sockets)
sudo ./example
```

Press the PS button on the controller — it will connect and print input events. See [Pi/README.md](Pi/README.md) for the full API reference.

## Supported controllers

| Controller | USB VID:PID | Bluetooth name | Status |
|-----------|-------------|----------------|--------|
| DualShock 3 (SIXAXIS) | `054C:0268` | `PLAYSTATION(R)3 Controller` | Full support — buttons, analog sticks, triggers, pressure-sensitive face buttons, accelerometer, gyroscope, LEDs, rumble |
| PS Move Navigation | `054C:042F` | `Navigation Controller` | Full support — left stick, D-pad, L1, L2, Cross, Circle, PS button, LED |

The Navigation Controller is detected automatically at connection time via its Bluetooth device name. Absent hardware (right stick, R1/R2, triangle, square, rumble motors, sensors) reports neutral/zero values.

## Architecture

```
┌─────────────────────────────────────────┐
│           Your application              │
│  ps3SetEventCallback()                  │
│  ps3SetConnectionCallback()             │
└──────────────┬──────────────────────────┘
               │
       ┌───────▼──────────┐
       │   Pi/libps3.a    │  Static C library
       │                  │
       │  ps3.c           │  API, LED/rumble commands
       │  ps3_parser.c    │  HID report parsing, event diffing
       │  ps3_l2cap.c     │  L2CAP socket accept/poll loop
       │  ps3_spp.c       │  HCI init, RFCOMM/SPP listener
       └──────────────────┘
               │
       BlueZ kernel sockets (L2CAP PSM 0x0011 + 0x0013)
               │
       ┌───────▼──────────┐
       │  PS3 Controller  │  Connects on PS button press
       └──────────────────┘

Pairing (one-time, over USB):
       ┌──────────────────┐    USB HID Feature Reports
       │  sixpair.exe     │───────────────────────────▶ Controller flash
       │  (Windows/libusb)│    0xF2 read / 0xF5 write
       └──────────────────┘
```

## System requirements

**Pi library:**
- Linux with BlueZ (tested on Raspberry Pi OS, should work on any Linux with `libbluetooth-dev`)
- GCC, Make
- Root or `CAP_NET_RAW + CAP_NET_ADMIN` capabilities

**sixpair:**
- Windows 10/11
- Visual Studio 2019+ with C++ workload
- CMake 3.20+
- libusb via [vcpkg](https://vcpkg.io)
- WinUSB driver installed via [Zadig](https://zadig.akeo.ie/) for the controller

## Background

The Pi library is a Linux port of [jvpernis/esp32-ps3](https://github.com/jvpernis/esp32-ps3), an ESP32/ESP-IDF library for PS3 controller support. The public API and parser logic are preserved; the Bluetooth transport layer was rewritten from scratch for BlueZ L2CAP sockets. The sixpair tool is a clean reimplementation using libusb control transfers, following the same protocol as the original Linux sixpair utility.

See [Pi/psNavResearch.md](Pi/psNavResearch.md) for detailed protocol research on adding Navigation Controller support to any existing DS3 driver.

## License

[MIT](LICENSE)
