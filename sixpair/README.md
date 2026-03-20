# sixpair

Bluetooth MAC pairing tool for PS3 DualShock 3 and PS Move Navigation Controller on Windows.

Connects to Sony controllers over USB and reads/writes the paired Bluetooth host address using HID Feature Reports — the same mechanism the PS3 console uses during USB pairing.

## Supported Controllers

| Controller | VID | PID |
|---|---|---|
| DualShock 3 / SIXAXIS | `054C` | `0268` |
| Navigation Controller | `054C` | `042F` |

## Prerequisites

- **Windows 10/11** (uses native Windows HID API)
- **Visual Studio 2019+** with C++ workload
- **CMake** 3.20+
- **vcpkg** ([install guide](https://vcpkg.io/en/getting-started))

## Build

```powershell
# Clone and enter the project
cd sixpair

# Configure (adjust VCPKG_ROOT to your vcpkg install path)
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake

# Build
cmake --build build --config Release
```

The binary will be at `build/Release/sixpair.exe`.

## Usage

### Show current pairing info

```powershell
sixpair.exe
```

Output:
```
Found 1 controller(s):

[0] Navigation Controller (PID 042F)
    Path: \\?\hid#vid_054c&pid_042f...
    Controller MAC:  00:06:F7:XX:XX:XX
    Paired Host MAC: AA:BB:CC:DD:EE:FF
```

### Pair to a new MAC

```powershell
# Pair ALL connected controllers to this MAC
sixpair.exe AA:BB:CC:DD:EE:FF

# Pair only the controller at index 0
sixpair.exe --device 0 AA:BB:CC:DD:EE:FF
```

### MAC address formats

All of these work:
- `AA:BB:CC:DD:EE:FF` (colon-separated)
- `AA-BB-CC-DD-EE-FF` (dash-separated)
- `AABBCCDDEEFF` (raw hex)

## Finding Your Bluetooth MAC

You need the MAC of the Bluetooth adapter on the host you want the controller to connect to.

**Windows (PowerShell):**
```powershell
Get-NetAdapter -Name "Bluetooth*" | Select-Object MacAddress
```

**Linux:**
```bash
hciconfig hci0 | grep "BD Address"
# or
bluetoothctl show | grep "Controller"
```

**Raspberry Pi / ESP32:**
Use whatever BT stack you're running — for BlueZ it's `hciconfig`, for ESP-IDF check `esp_bt_dev_get_address()`.

## Troubleshooting

**"No supported Sony controllers found"**
- Make sure the controller is connected via **USB cable**, not Bluetooth
- Check Device Manager for `HID-compliant game controller` under Human Interface Devices

**"Could not open device"**
- Run as **Administrator** — Windows sometimes restricts HID access
- Make sure no other software (DS4Windows, Steam, etc.) has exclusive access to the device

**"Failed to read Feature Report 0xF2"**
- The device was enumerated but the HID communication failed
- Try a different USB port or cable
- On some systems, the default Windows HID driver needs to be active (not WinUSB/libusb)

## How It Works

PS3 controllers don't use standard Bluetooth pairing (no PIN, no SSP). Instead:

1. Controller is connected via USB
2. Host writes its BT MAC to the controller via **Feature Report 0xF5**
3. Controller stores this MAC in flash
4. On next PS button press, controller initiates BT connection to that stored MAC

This tool performs step 2. Feature Report 0xF2 reads back the controller's own MAC and the currently stored host MAC for verification.

## Protocol Details

**Feature Report 0xF2 (Read — 17 bytes payload):**
```
Offset  Content
0       Report ID (0xF2)
1       0x01
2-3     Reserved (0x00)
4-9     Controller BT MAC (big-endian)
10-15   Paired Host MAC (big-endian)
16      Reserved
```

**Feature Report 0xF5 (Write — 7 bytes payload):**
```
Offset  Content
0       Report ID (0xF5)
1       0x01 (sub-command: set host)
2-7     New Host MAC (big-endian)
```

## License

Public domain / MIT — do whatever you want with it.
