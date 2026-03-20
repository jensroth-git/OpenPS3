/**
 * sixpair - Bluetooth MAC Pairing Tool for PS3 Controllers
 *
 * Uses raw libusb control transfers (no hidapi, no Windows HID driver).
 * This is the same approach the original Linux sixpair tool uses.
 *
 * Supported devices:
 *   - DualShock 3 / SIXAXIS  (VID 054C, PID 0268)
 *   - Navigation Controller   (VID 054C, PID 042F)
 *
 * IMPORTANT: On Windows you need WinUSB or libusb-win32 driver installed
 * for the controller. Use Zadig (https://zadig.akeo.ie/) to replace the
 * default HID driver with WinUSB while the controller is connected via USB.
 *
 * Usage:
 *   sixpair                          Show currently paired MAC for all connected controllers
 *   sixpair AA:BB:CC:DD:EE:FF        Pair all connected controllers to the given MAC
 *   sixpair --device 0 AA:BB:CC:...  Pair only device at index 0
 *
 * Build:
 *   Requires: libusb (via vcpkg)
 *   cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=[vcpkg root]/scripts/buildsystems/vcpkg.cmake
 *   cmake --build build --config Release
 */

#include <libusb.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

static constexpr uint16_t SONY_VID = 0x054C;

struct DeviceInfo {
    uint16_t    pid;
    const char* name;
};

static constexpr DeviceInfo SUPPORTED_DEVICES[] = {
    { 0x0268, "DualShock 3 / SIXAXIS" },
    { 0x042F, "Navigation Controller"  },
};

// USB HID class requests via control transfers
static constexpr uint8_t  HID_GET_REPORT           = 0x01;
static constexpr uint8_t  HID_SET_REPORT           = 0x09;
static constexpr uint16_t HID_REPORT_TYPE_FEATURE  = 0x0300;
static constexpr unsigned int USB_TIMEOUT_MS        = 5000;

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static const char* device_name_for_pid(uint16_t pid) {
    for (const auto& d : SUPPORTED_DEVICES) {
        if (d.pid == pid) return d.name;
    }
    return "Unknown Sony Device";
}

static bool is_supported_pid(uint16_t pid) {
    for (const auto& d : SUPPORTED_DEVICES) {
        if (d.pid == pid) return true;
    }
    return false;
}

static std::string format_mac(const uint8_t mac[6]) {
    char buf[18];
    snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return std::string(buf);
}

static bool parse_mac(const char* str, uint8_t out[6]) {
    unsigned int b[6];
    if (sscanf(str, "%02x:%02x:%02x:%02x:%02x:%02x",
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6) {
        for (int i = 0; i < 6; i++) out[i] = static_cast<uint8_t>(b[i]);
        return true;
    }
    if (sscanf(str, "%02x-%02x-%02x-%02x-%02x-%02x",
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6) {
        for (int i = 0; i < 6; i++) out[i] = static_cast<uint8_t>(b[i]);
        return true;
    }
    if (strlen(str) == 12 &&
        sscanf(str, "%02x%02x%02x%02x%02x%02x",
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6) {
        for (int i = 0; i < 6; i++) out[i] = static_cast<uint8_t>(b[i]);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// USB HID Feature Reports via libusb control transfers
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// PS3 controller operations
// ---------------------------------------------------------------------------

struct Controller {
    libusb_device*        usb_dev;
    libusb_device_handle* handle;
    uint16_t              pid;
    uint8_t               bus;
    uint8_t               addr;
};

/// Read controller's own BT MAC via Feature Report 0xF2.
/// With libusb, report ID is in wValue — data buffer does NOT have it prepended.
static bool read_controller_mac(libusb_device_handle* handle, int itfnum,
                                 uint8_t controller_mac[6]) {
    uint8_t buf[17];
    memset(buf, 0, sizeof(buf));

    int res = libusb_control_transfer(
        handle,
        LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE,
        HID_GET_REPORT,
        HID_REPORT_TYPE_FEATURE | 0xF2,
        itfnum,
        buf, sizeof(buf),
        USB_TIMEOUT_MS
    );
    if (res < 0) {
        fprintf(stderr, "    ERROR: GET_REPORT(0xF2) failed: %s\n",
                libusb_strerror(static_cast<libusb_error>(res)));
        return false;
    }
    // Controller MAC at bytes 4-9
    memcpy(controller_mac, &buf[4], 6);
    return true;
}

/// Read the currently paired host MAC via Feature Report 0xF5.
/// This is exactly how the original sixpair.c reads it:
///   wValue = 0x03F5, 8 bytes returned, MAC at bytes [2..7]
static bool read_paired_mac(libusb_device_handle* handle, int itfnum,
                             uint8_t host_mac[6]) {
    uint8_t buf[8];
    memset(buf, 0, sizeof(buf));

    int res = libusb_control_transfer(
        handle,
        LIBUSB_ENDPOINT_IN | LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE,
        HID_GET_REPORT,
        HID_REPORT_TYPE_FEATURE | 0xF5,
        itfnum,
        buf, sizeof(buf),
        USB_TIMEOUT_MS
    );
    if (res < 0) {
        fprintf(stderr, "    ERROR: GET_REPORT(0xF5) failed: %s\n",
                libusb_strerror(static_cast<libusb_error>(res)));
        return false;
    }
    // Original sixpair: MAC at msg[2]..msg[7]
    memcpy(host_mac, &buf[2], 6);
    return true;
}

/// Write a new host MAC to the controller.
/// Exactly matches original sixpair.c:
///   wValue = 0x03F5, 8 bytes: [0x01, 0x00, MAC[0..5]]
static bool write_pairing_mac(libusb_device_handle* handle, int itfnum,
                               const uint8_t new_host_mac[6]) {
    uint8_t buf[8];
    buf[0] = 0x01;
    buf[1] = 0x00;
    memcpy(&buf[2], new_host_mac, 6);

    int res = libusb_control_transfer(
        handle,
        LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_CLASS | LIBUSB_RECIPIENT_INTERFACE,
        HID_SET_REPORT,
        HID_REPORT_TYPE_FEATURE | 0xF5,
        itfnum,
        buf, sizeof(buf),
        USB_TIMEOUT_MS
    );
    if (res < 0) {
        fprintf(stderr, "    ERROR: SET_REPORT(0xF5) failed: %s\n",
                libusb_strerror(static_cast<libusb_error>(res)));
        return false;
    }
    return true;
}

/// Find the HID interface number for a device (bInterfaceClass == 3).
/// The original sixpair iterates interfaces and uses the actual itfnum.
static int find_hid_interface(libusb_device* dev) {
    struct libusb_config_descriptor* config = nullptr;
    if (libusb_get_active_config_descriptor(dev, &config) != 0) return -1;

    int result = -1;
    for (int i = 0; i < config->bNumInterfaces; i++) {
        const struct libusb_interface* iface = &config->interface[i];
        for (int j = 0; j < iface->num_altsetting; j++) {
            if (iface->altsetting[j].bInterfaceClass == 3) {  // HID
                result = iface->altsetting[j].bInterfaceNumber;
                break;
            }
        }
        if (result >= 0) break;
    }

    libusb_free_config_descriptor(config);
    return result;
}

/// Enumerate all connected Sony controllers.
static std::vector<Controller> enumerate_controllers(libusb_context* ctx) {
    std::vector<Controller> result;
    libusb_device** dev_list = nullptr;
    ssize_t count = libusb_get_device_list(ctx, &dev_list);
    if (count < 0) return result;

    for (ssize_t i = 0; i < count; i++) {
        libusb_device_descriptor desc;
        if (libusb_get_device_descriptor(dev_list[i], &desc) != 0) continue;
        if (desc.idVendor == SONY_VID && is_supported_pid(desc.idProduct)) {
            Controller ctrl{};
            ctrl.usb_dev = dev_list[i];
            ctrl.handle  = nullptr;
            ctrl.pid     = desc.idProduct;
            ctrl.bus     = libusb_get_bus_number(dev_list[i]);
            ctrl.addr    = libusb_get_device_address(dev_list[i]);
            libusb_ref_device(ctrl.usb_dev);
            result.push_back(ctrl);
        }
    }
    libusb_free_device_list(dev_list, 1);
    return result;
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------

static void print_usage(const char* argv0) {
    printf("sixpair - Bluetooth MAC Pairing Tool for PS3 Controllers\n\n");
    printf("Uses raw libusb (bypasses Windows HID driver).\n");
    printf("On Windows, install WinUSB driver via Zadig (https://zadig.akeo.ie/).\n\n");
    printf("Usage:\n");
    printf("  %s                              Show pairing info\n", argv0);
    printf("  %s <MAC>                        Pair all controllers to MAC\n", argv0);
    printf("  %s --device <N> <MAC>           Pair only device N\n\n", argv0);
    printf("MAC formats: AA:BB:CC:DD:EE:FF | AA-BB-CC-DD-EE-FF | AABBCCDDEEFF\n\n");
    printf("Supported:\n");
    for (const auto& d : SUPPORTED_DEVICES)
        printf("  %04X:%04X  %s\n", SONY_VID, d.pid, d.name);
}

int main(int argc, char* argv[]) {
    const char* target_mac_str = "";
    int target_device = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]); return 0;
        }
        else if ((strcmp(argv[i], "--device") == 0 || strcmp(argv[i], "-d") == 0) && i + 1 < argc)
            target_device = atoi(argv[++i]);
        else if (!target_mac_str)
            target_mac_str = argv[i];
        else {
            fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            print_usage(argv[0]); return 1;
        }
    }

    uint8_t target_mac[6] = {};
    bool do_pair = false;
    if (target_mac_str) {
        if (!parse_mac(target_mac_str, target_mac)) {
            fprintf(stderr, "ERROR: Invalid MAC: %s\n", target_mac_str);
            return 1;
        }
        do_pair = true;
    }

    libusb_context* ctx = nullptr;
    if (libusb_init(&ctx) != 0) {
        fprintf(stderr, "ERROR: libusb_init failed\n");
        return 1;
    }

    auto controllers = enumerate_controllers(ctx);
    if (controllers.empty()) {
        printf("No supported Sony controllers found via USB.\n\n");
        printf("Checklist:\n");
        printf("  1. Controller connected via USB cable (not Bluetooth)\n");
        printf("  2. On Windows: WinUSB driver installed via Zadig\n");
        printf("     (Zadig -> select controller -> WinUSB -> Replace Driver)\n");
        libusb_exit(ctx);
        return 1;
    }

    printf("Found %zu controller(s):\n\n", controllers.size());
    int success_count = 0, error_count = 0;

    for (size_t i = 0; i < controllers.size(); i++) {
        auto& ctrl = controllers[i];
        printf("[%zu] %s (PID %04X) bus %d addr %d\n",
               i, device_name_for_pid(ctrl.pid), ctrl.pid, ctrl.bus, ctrl.addr);

        if (target_device >= 0 && static_cast<int>(i) != target_device) {
            printf("    (skipped)\n\n"); continue;
        }

        int rc = libusb_open(ctrl.usb_dev, &ctrl.handle);
        if (rc != 0) {
            fprintf(stderr, "    ERROR: open failed: %s\n",
                    libusb_strerror(static_cast<libusb_error>(rc)));
            if (rc == LIBUSB_ERROR_NOT_SUPPORTED || rc == LIBUSB_ERROR_ACCESS)
                fprintf(stderr, "    -> Install WinUSB driver via Zadig.\n");
            error_count++; continue;
        }

        // Find the HID interface number (original sixpair does this too)
        int itfnum = find_hid_interface(ctrl.usb_dev);
        if (itfnum < 0) {
            fprintf(stderr, "    ERROR: No HID interface found on device.\n");
            libusb_close(ctrl.handle); error_count++; continue;
        }
        printf("    HID interface:   %d\n", itfnum);

        libusb_set_auto_detach_kernel_driver(ctrl.handle, 1);
        rc = libusb_claim_interface(ctrl.handle, itfnum);
        if (rc != 0) {
            fprintf(stderr, "    ERROR: claim interface %d failed: %s\n",
                    itfnum, libusb_strerror(static_cast<libusb_error>(rc)));
            libusb_close(ctrl.handle); error_count++; continue;
        }

        uint8_t controller_mac[6], current_host_mac[6];
        if (!read_controller_mac(ctrl.handle, itfnum, controller_mac) ||
            !read_paired_mac(ctrl.handle, itfnum, current_host_mac)) {
            libusb_release_interface(ctrl.handle, itfnum);
            libusb_close(ctrl.handle); error_count++; continue;
        }

        printf("    Controller MAC:  %s\n", format_mac(controller_mac).c_str());
        printf("    Paired Host MAC: %s\n", format_mac(current_host_mac).c_str());

        if (do_pair) {
            printf("    New Host MAC:    %s\n", format_mac(target_mac).c_str());
            if (memcmp(current_host_mac, target_mac, 6) == 0) {
                printf("    -> Already paired.\n");
                success_count++;
            } else if (!write_pairing_mac(ctrl.handle, itfnum, target_mac)) {
                fprintf(stderr, "    -> FAILED!\n");
                error_count++;
            } else {
                // Verify by re-reading 0xF5
                uint8_t v_host[6];
                if (read_paired_mac(ctrl.handle, itfnum, v_host) &&
                    memcmp(v_host, target_mac, 6) == 0) {
                    printf("    -> SUCCESS: verified.\n");
                } else {
                    printf("    -> Write sent. Unplug & re-check to verify.\n");
                }
                success_count++;
            }
        }

        printf("\n");
        libusb_release_interface(ctrl.handle, itfnum);
        libusb_close(ctrl.handle);
    }

    for (auto& c : controllers) libusb_unref_device(c.usb_dev);
    if (do_pair) printf("---\nDone: %d ok, %d failed.\n", success_count, error_count);
    libusb_exit(ctx);
    return error_count > 0 ? 1 : 0;
}