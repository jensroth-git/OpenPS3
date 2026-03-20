#include <stdio.h>
#include <signal.h>
#include <unistd.h>
#include "ps3.h"

static volatile int running = 1;

static const char *battery_str(enum ps3_status_battery b)
{
    switch (b) {
        case ps3_status_battery_shutdown: return "SHUTDOWN";
        case ps3_status_battery_dying:    return "DYING";
        case ps3_status_battery_low:      return "LOW";
        case ps3_status_battery_high:     return "HIGH";
        case ps3_status_battery_full:     return "FULL";
        case ps3_status_battery_charging: return "CHARGING";
        default:                          return "UNKNOWN";
    }
}

void on_connect(uint8_t is_connected)
{
    if (is_connected) {
        const char *type = (ps3GetControllerType() == ps3_controller_nav)
                         ? "Navigation" : "DualShock 3";
        printf("\n=== Controller CONNECTED [%s] ===\n", type);
        ps3SetLed(1);
    } else {
        printf("\n=== Controller DISCONNECTED ===\n");
    }
}

void on_event(ps3_t ps3, ps3_event_t event)
{
    /* --- Controller type (re-check each packet) --- */
    static ps3_controller_type_t last_type = ps3_controller_ds3;
    if (ps3.controller_type != last_type) {
        last_type = ps3.controller_type;
        printf("[TYPE] %s\n", last_type == ps3_controller_nav ? "Navigation" : "DualShock 3");
    }

    /* --- Button down events --- */
    if (event.button_down.cross)    printf("[BTN DOWN] Cross\n");
    if (event.button_down.circle)   printf("[BTN DOWN] Circle\n");
    if (event.button_down.triangle) printf("[BTN DOWN] Triangle\n");
    if (event.button_down.square)   printf("[BTN DOWN] Square\n");
    if (event.button_down.up)       printf("[BTN DOWN] D-Pad Up\n");
    if (event.button_down.down)     printf("[BTN DOWN] D-Pad Down\n");
    if (event.button_down.left)     printf("[BTN DOWN] D-Pad Left\n");
    if (event.button_down.right)    printf("[BTN DOWN] D-Pad Right\n");
    if (event.button_down.l1)       printf("[BTN DOWN] L1\n");
    if (event.button_down.r1)       printf("[BTN DOWN] R1\n");
    if (event.button_down.l2)       printf("[BTN DOWN] L2\n");
    if (event.button_down.r2)       printf("[BTN DOWN] R2\n");
    if (event.button_down.l3)       printf("[BTN DOWN] L3 (stick click)\n");
    if (event.button_down.r3)       printf("[BTN DOWN] R3 (stick click)\n");
    if (event.button_down.start)    printf("[BTN DOWN] Start\n");
    if (event.button_down.select)   printf("[BTN DOWN] Select\n");
    if (event.button_down.ps)       printf("[BTN DOWN] PS\n");

    /* --- Button up events --- */
    if (event.button_up.cross)      printf("[BTN UP]   Cross\n");
    if (event.button_up.circle)     printf("[BTN UP]   Circle\n");
    if (event.button_up.triangle)   printf("[BTN UP]   Triangle\n");
    if (event.button_up.square)     printf("[BTN UP]   Square\n");
    if (event.button_up.up)         printf("[BTN UP]   D-Pad Up\n");
    if (event.button_up.down)       printf("[BTN UP]   D-Pad Down\n");
    if (event.button_up.left)       printf("[BTN UP]   D-Pad Left\n");
    if (event.button_up.right)      printf("[BTN UP]   D-Pad Right\n");
    if (event.button_up.l1)         printf("[BTN UP]   L1\n");
    if (event.button_up.r1)         printf("[BTN UP]   R1\n");
    if (event.button_up.l2)         printf("[BTN UP]   L2\n");
    if (event.button_up.r2)         printf("[BTN UP]   R2\n");
    if (event.button_up.l3)         printf("[BTN UP]   L3\n");
    if (event.button_up.r3)         printf("[BTN UP]   R3\n");
    if (event.button_up.start)      printf("[BTN UP]   Start\n");
    if (event.button_up.select)     printf("[BTN UP]   Select\n");
    if (event.button_up.ps)         printf("[BTN UP]   PS\n");

    /* --- Analog sticks (only when changed) --- */
    if (event.analog_changed.stick.lx || event.analog_changed.stick.ly) {
        printf("[STICK L]  X=%4d  Y=%4d\n", ps3.analog.stick.lx, ps3.analog.stick.ly);
    }
    if (event.analog_changed.stick.rx || event.analog_changed.stick.ry) {
        printf("[STICK R]  X=%4d  Y=%4d\n", ps3.analog.stick.rx, ps3.analog.stick.ry);
    }

    /* --- Analog trigger pressure (only when changed) --- */
    if (event.analog_changed.button.l2) {
        printf("[TRIGGER]  L2 pressure=%3d\n", ps3.analog.button.l2);
    }
    if (event.analog_changed.button.r2) {
        printf("[TRIGGER]  R2 pressure=%3d\n", ps3.analog.button.r2);
    }
    if (event.analog_changed.button.l1) {
        printf("[TRIGGER]  L1 pressure=%3d\n", ps3.analog.button.l1);
    }
    if (event.analog_changed.button.r1) {
        printf("[TRIGGER]  R1 pressure=%3d\n", ps3.analog.button.r1);
    }

    /* --- Analog face button pressure (only when changed) --- */
    if (event.analog_changed.button.cross) {
        printf("[PRESSURE] Cross=%3d\n", ps3.analog.button.cross);
    }
    if (event.analog_changed.button.circle) {
        printf("[PRESSURE] Circle=%3d\n", ps3.analog.button.circle);
    }
    if (event.analog_changed.button.triangle) {
        printf("[PRESSURE] Triangle=%3d\n", ps3.analog.button.triangle);
    }
    if (event.analog_changed.button.square) {
        printf("[PRESSURE] Square=%3d\n", ps3.analog.button.square);
    }

    /* --- Analog D-pad pressure (only when changed) --- */
    if (event.analog_changed.button.up) {
        printf("[PRESSURE] DPad-Up=%3d\n", ps3.analog.button.up);
    }
    if (event.analog_changed.button.down) {
        printf("[PRESSURE] DPad-Down=%3d\n", ps3.analog.button.down);
    }
    if (event.analog_changed.button.left) {
        printf("[PRESSURE] DPad-Left=%3d\n", ps3.analog.button.left);
    }
    if (event.analog_changed.button.right) {
        printf("[PRESSURE] DPad-Right=%3d\n", ps3.analog.button.right);
    }

    /* --- Sensors (DS3 only, print periodically to avoid spam) --- */
    static int sensor_tick = 0;
    if (ps3.controller_type == ps3_controller_ds3 && ++sensor_tick >= 100) {
        sensor_tick = 0;
        printf("[SENSOR]   Accel X=%5d  Y=%5d  Z=%5d  | Gyro Z=%5d\n",
               ps3.sensor.accelerometer.x,
               ps3.sensor.accelerometer.y,
               ps3.sensor.accelerometer.z,
               ps3.sensor.gyroscope.z);
    }

    /* --- Status (print on change) --- */
    static enum ps3_status_battery last_batt = 0;
    if (ps3.status.battery != last_batt) {
        last_batt = ps3.status.battery;
        printf("[STATUS]   Battery=%s  Charging=%d  Connection=%s  Rumbling=%d\n",
               battery_str(ps3.status.battery),
               ps3.status.charging,
               ps3.status.connection == ps3_status_connection_bluetooth ? "BT" : "USB",
               ps3.status.rumbling);
    }

    /* --- PS button exits --- */
    if (event.button_down.ps) {
        printf("\nPS button pressed — exiting.\n");
        running = 0;
    }
}

void sigint_handler(int sig)
{
    (void)sig;
    running = 0;
}

int main(void)
{
    signal(SIGINT, sigint_handler);

    ps3SetConnectionCallback(on_connect);
    ps3SetEventCallback(on_event);

    ps3SetBluetoothMacAddress((const uint8_t[]){0xba, 0xda, 0x55, 0x55, 0xad, 0xab});

    ps3Init();

    printf("Waiting for PS3 controller...\n");
    printf("(requires root or CAP_NET_RAW+CAP_NET_ADMIN)\n");

    while (running) {
        sleep(1);
    }

    ps3Deinit();
    printf("Bye!\n");
    return 0;
}
