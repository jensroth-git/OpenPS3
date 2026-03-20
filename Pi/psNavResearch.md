# Adding PS Move Navigation Controller to your DualShock 3 driver

The PS Move Navigation Controller (CECH-ZCS1) is, at the protocol level, **a stripped-down DualShock 3**. It uses the identical Bluetooth connection flow, identical L2CAP channel setup, identical pairing mechanism, identical activation command, and identical 49-byte input report format. If your driver already handles the DS3, the minimum change required is adding a single Product ID (`0x042F`) to your device recognition logic. Everything else—from the L2CAP PSM values to the Feature Report activation sequence—is byte-for-byte the same. The rest of this report details the nuances that matter for a robust implementation.

## One PID stands between you and full support

Both controllers share Sony's Vendor ID **`0x054C`** but use different Product IDs:

| Controller | VID | PID | Bluetooth device name |
|---|---|---|---|
| DualShock 3 / SIXAXIS | `0x054C` | **`0x0268`** | "PLAYSTATION(R)3 Controller" |
| Navigation Controller | `0x054C` | **`0x042F`** | "Navigation Controller" |

The Bluetooth Class of Device is identical: **`0x002504`** (Major: Peripheral, Minor: Joystick, Service Class: none). Both controllers advertise the same broken HID service via SDP, and both present 148-byte native HID report descriptors that are structurally identical and equally malformed (Collection types swapped between Physical and Application). The PS3 console never reads SDP or the HID descriptor from either controller—it uses hardcoded protocol knowledge—which is why Sony never bothered fixing the descriptors.

**The single most common reason** a system supporting DS3 fails to recognize the Navigation Controller is a PID whitelist that only includes `0x0268`. Adding `0x042F` and routing it through the same code path is the critical first step.

## Bluetooth connection and pairing are identical

The Navigation Controller uses the exact same non-standard Bluetooth pairing and connection sequence as the DS3:

**Pairing (USB-based, no Bluetooth PIN):** Connect the controller via USB, then write the host's Bluetooth MAC address to **Feature Report `0xF5`** (8 bytes: `[0xF5, 0x01, MAC[0..5]]`). Read the controller's own MAC via **Feature Report `0xF2`** (17 bytes; MAC at bytes 4–9, big-endian). No Bluetooth-level PIN, SSP, or link key exchange occurs. The `sixpair` tool and BlueZ `sixaxis` plugin work for both controllers without modification.

**Bluetooth connection sequence (controller-initiated):** After pressing the PS button, the controller initiates an ACL connection to the stored host MAC, then opens two L2CAP channels:

1. **HID Control** — PSM `0x0011`
2. **HID Interrupt** — PSM `0x0013`

The host must accept incoming connections (page scan mode), perform a role switch to become piconet master, and then send the **activation command** on the HID Control channel: a SET_REPORT (Feature) with HIDP header `0x53`, Report ID `0xF4`, and payload **`0x42, 0x03, 0x00, 0x00`**. Without this activation, neither controller transmits input reports. This sequence is byte-identical for both devices.

There is **no cryptographic authentication** or challenge-response for either controller. Security relies entirely on physical USB access for initial pairing. Both controllers connect without Bluetooth bonding, which means hosts enforcing `ClassicBondedOnly` (e.g., for CVE-2023-45866 mitigation) will reject both devices equally.

## The 49-byte input report is the same structure, different contents

Both controllers send **Report ID `0x01`**, **49 bytes**, at approximately **100 Hz** over the HID Interrupt channel (prefixed with `0xA1` over Bluetooth). The byte layout is identical; the Navigation Controller simply reports neutral/zero values for hardware it lacks:

| Offset | Field | DS3 | Nav Controller |
|--------|-------|-----|----------------|
| 0 | Report ID | `0x01` | `0x01` |
| 1 | Reserved | `0x00`/`0x01` | Same |
| 2 | Buttons byte 1: Select(0), L3(1), R3(2), Start(3), D-Up(4), D-Right(5), D-Down(6), D-Left(7) | All active | L3, D-pad active; Select/R3/Start = 0 |
| 3 | Buttons byte 2: L2(0), R2(1), L1(2), R1(3), △(4), ○(5), ✕(6), □(7) | All active | L2, L1, ○, ✕ active; R2/R1/△/□ = 0 |
| 4 | PS button (bit 0) | Active | Active |
| 6–7 | Left stick X, Y | `0x00`–`0xFF` | `0x00`–`0xFF` (functional) |
| 8–9 | Right stick X, Y | `0x00`–`0xFF` | **Fixed ~`0x80`** (no hardware) |
| 14–17 | D-pad pressure (Up/Right/Down/Left) | `0x00`–`0xFF` | Functional |
| 18 | L2 analog pressure | `0x00`–`0xFF` | Functional |
| 19–21 | R2/L1/R1 pressure | Active | R2/R1 = `0x00`; L1 functional |
| 22–25 | △/○/✕/□ pressure | Active | ○/✕ functional; △/□ = `0x00` |
| 29 | Battery level | Available | Available |
| 41–42 | Accelerometer X (big-endian) | Live data | **`0x00`** (no hardware) |
| 43–44 | Accelerometer Y | Live data | `0x00` |
| 45–46 | Accelerometer Z | Live data | `0x00` (some revisions send non-zero) |
| 47–48 | Gyroscope Z (big-endian) | Live data | `0x00` (some revisions send non-zero) |

The **physical buttons** on the Navigation Controller are: left analog stick (with L3 click), D-pad, L1, L2 (analog trigger), Cross (✕), Circle (○), and PS button. That's 9 inputs plus one analog stick. Every other field in the report exists but carries no meaningful data.

One parsing subtlety: the Linux kernel byte-swaps the accelerometer/gyro values at offsets 41–48 from big-endian to little-endian for the DS3, but **skips this swap for the Navigation Controller** since those bytes are zero/undefined. If your driver applies the swap unconditionally, it's harmless on zeroes but technically incorrect—a clean implementation should gate the swap on controller type.

**Host-specific packet format:** The HID transport layer may add a header before the 49-byte report. On ESP32/Bluedroid, L2CAP delivers a 50-byte payload: `[0x02][49-byte report]`. Other stacks (e.g. Linux HIDP) may use `[0xA1][49-byte report]`. The report structure (offsets 0–48) is identical; only the transport prefix differs.

**Sensor bytes vary by revision:** Some Navigation Controller revisions send non-zero values in Accel Z and Gyroscope Z (report bytes 45–48). Accel X and Y (bytes 41–44) appear reliably zero across tested units. For packet-based controller detection (when PID is unavailable at connection time): check Accel X/Y for all-zero, then inspect Accel Z high byte—DS3 real sensor readings use high byte ≥ 0x30 (e.g. 0x33FC), while Nav sends 0 or garbage (e.g. 0x23FB).

## Output reports, LEDs, and rumble: same format, no effect

The output report is **Report ID `0x01`, 48 bytes**, sent via SET_REPORT on the HID Control channel (header `0x52`). The format is identical for both controllers:

| Offset | Purpose | DS3 | Nav Controller |
|--------|---------|-----|----------------|
| 2–3 | Right (weak) motor: duration, on/off | Functional | **No motor** |
| 4–5 | Left (strong) motor: duration, force (`0x00`–`0xFF`) | Functional | **No motor** |
| 10 | LED bitmask (bit1=LED1 … bit4=LED4) | 4 LEDs | **1 LED** (bit 0 = `0x01` only) |
| 11–30 | LED blink parameters (5 bytes × 4 LEDs) | All functional | Only LED 1 |

The Navigation Controller **accepts** output reports silently but has no rumble motors and only one status LED. Sending rumble commands is harmless. The Linux kernel registers only 1 LED for the Navigation Controller versus 4 for the DS3.

## What to change in a working DS3 driver

For a developer with existing DS3 Bluetooth support, here is a prioritized checklist of required and recommended changes:

- **Required: Add PID `0x042F`** to your device recognition logic alongside `0x0268`. Route it through the same connection, pairing, and activation code paths—they are identical. On hosts where PID is not available at connection time (e.g. some embedded stacks), use packet-based detection: if Accel X/Y (report bytes 41–44) are all zero, treat as Navigation Controller.

- **Required: Accept the Navigation Controller's SDP/HID descriptor** without errors. If your driver validates the HID descriptor, either skip validation (as the PS3 does) or replace the descriptor entirely. Both controllers ship broken descriptors that no compliant HID parser handles correctly.

- **Recommended: Gate the accelerometer/gyro byte-swap** on controller type. For PID `0x042F`, skip the `swap(rd[41], rd[42])` through `swap(rd[47], rd[48])` operations since those bytes contain no sensor data.

- **Recommended: Adjust input mapping** to expose only the Navigation Controller's physical inputs (left stick X/Y, D-pad, L1, L2, L3, Cross, Circle, PS button). Map absent buttons to nothing rather than exposing phantom zero-state inputs.

- **Recommended: Reduce LED count** to 1 and disable rumble feedback paths for PID `0x042F` to avoid wasted output report traffic.

- **Optional: Handle hardware revisions gracefully**. Sony shipped multiple Navigation Controller revisions with slightly different native report descriptors. Complete descriptor replacement (rather than patching) is the robust approach, as the Linux kernel learned.

## Conclusion

The Navigation Controller is architecturally a DualShock 3 with half the hardware removed. At the Bluetooth protocol level—connection initiation, L2CAP channels, pairing mechanism, activation sequence, report structure, and authentication—the two devices are **indistinguishable** except for the Product ID. The 49-byte input report uses the same byte layout; absent hardware simply reports neutral values. No changes to your Bluetooth stack, L2CAP handling, pairing flow, or HID transport are needed. The entire integration reduces to PID recognition, input mapping adjustments, and minor output report optimizations. The Linux kernel's `hid-sony.c` driver, which has maintained both controllers for over a decade, confirms this with shared code paths gated almost exclusively on quirk flags that differ only in which PID triggered them.