#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/ioctl.h>

#include <bluetooth/bluetooth.h>
#include <bluetooth/hci.h>
#include <bluetooth/hci_lib.h>

#include "ps3.h"
#include "ps3_int.h"
#include "ps3_log.h"

#define PS3_TAG "PS3"

/********************************************************************************/
/*                              C O N S T A N T S                               */
/********************************************************************************/

static const uint8_t hid_cmd_payload_ps3_enable[] = { 0x42, 0x03, 0x00, 0x00 };
static const uint8_t hid_cmd_payload_led_arguments[] = { 0xff, 0x27, 0x10, 0x00, 0x32 };


/********************************************************************************/
/*                         L O C A L    V A R I A B L E S                       */
/********************************************************************************/

static ps3_connection_callback_t ps3_connection_cb = NULL;
static ps3_connection_object_callback_t ps3_connection_object_cb = NULL;
static void *ps3_connection_object = NULL;


static ps3_event_callback_t ps3_event_cb = NULL;
static ps3_event_object_callback_t ps3_event_object_cb = NULL;
static void *ps3_event_object = NULL;

static bool is_active = false;
static ps3_controller_type_t controller_type = ps3_controller_ds3;
void (*ps3_debug_print)(const char *) = NULL;


/********************************************************************************/
/*                      P U B L I C    F U N C T I O N S                        */
/********************************************************************************/

void ps3Init()
{
    ps3_spp_init();
    ps3_l2cap_init_services();
}

void ps3Deinit()
{
    ps3_l2cap_deinit_services();
    ps3_spp_deinit();
}

bool ps3IsConnected()
{
    return is_active;
}

ps3_controller_type_t ps3GetControllerType()
{
    return controller_type;
}

void ps3Enable()
{
    uint16_t len = sizeof(hid_cmd_payload_ps3_enable);
    hid_cmd_t hid_cmd;

    hid_cmd.code = hid_cmd_code_set_report | hid_cmd_code_type_feature;
    hid_cmd.identifier = hid_cmd_identifier_ps3_enable;

    memcpy( hid_cmd.data, hid_cmd_payload_ps3_enable, len);

    ps3_l2cap_send_hid( &hid_cmd, len );
}

void ps3Cmd( ps3_cmd_t cmd )
{
    hid_cmd_t hid_cmd = { .data = {0} };
    uint16_t len = sizeof(hid_cmd.data);

    hid_cmd.code = hid_cmd_code_set_report | hid_cmd_code_type_output;
    hid_cmd.identifier = hid_cmd_identifier_ps3_control;

    if (controller_type == ps3_controller_ds3) {
        hid_cmd.data[ps3_control_packet_index_rumble_right_duration]  = cmd.rumble_right_duration;
        hid_cmd.data[ps3_control_packet_index_rumble_right_intensity] = cmd.rumble_right_intensity;
        hid_cmd.data[ps3_control_packet_index_rumble_left_duration]   = cmd.rumble_left_duration;
        hid_cmd.data[ps3_control_packet_index_rumble_left_intensity]  = cmd.rumble_left_intensity;
    }

    hid_cmd.data[ps3_control_packet_index_leds] = 0;

    if (controller_type == ps3_controller_nav) {
        if (cmd.led1 || cmd.led2 || cmd.led3 || cmd.led4) {
            hid_cmd.data[ps3_control_packet_index_leds] |= ps3_led_mask_led1;
            memcpy( hid_cmd.data + ps3_control_packet_index_led1_arguments, hid_cmd_payload_led_arguments, sizeof(hid_cmd_payload_led_arguments));
        }
    } else {
        if (cmd.led1) hid_cmd.data[ps3_control_packet_index_leds] |= ps3_led_mask_led1;
        if (cmd.led2) hid_cmd.data[ps3_control_packet_index_leds] |= ps3_led_mask_led2;
        if (cmd.led3) hid_cmd.data[ps3_control_packet_index_leds] |= ps3_led_mask_led3;
        if (cmd.led4) hid_cmd.data[ps3_control_packet_index_leds] |= ps3_led_mask_led4;

        if (cmd.led1) memcpy( hid_cmd.data + ps3_control_packet_index_led1_arguments, hid_cmd_payload_led_arguments, sizeof(hid_cmd_payload_led_arguments));
        if (cmd.led2) memcpy( hid_cmd.data + ps3_control_packet_index_led2_arguments, hid_cmd_payload_led_arguments, sizeof(hid_cmd_payload_led_arguments));
        if (cmd.led3) memcpy( hid_cmd.data + ps3_control_packet_index_led3_arguments, hid_cmd_payload_led_arguments, sizeof(hid_cmd_payload_led_arguments));
        if (cmd.led4) memcpy( hid_cmd.data + ps3_control_packet_index_led4_arguments, hid_cmd_payload_led_arguments, sizeof(hid_cmd_payload_led_arguments));
    }

    ps3_l2cap_send_hid( &hid_cmd, len );
}

void ps3SetLed( uint8_t player )
{
    ps3_cmd_t cmd = {0};
    ps3SetLedCmd(&cmd, player);
    ps3Cmd(cmd);
}

void ps3SetLedCmd( ps3_cmd_t *cmd, uint8_t player )
{
    if( (cmd->led4 = player >= 4) != 0 ) player -= 4;
    if( (cmd->led3 = player >= 3) != 0 ) player -= 3;
    if( (cmd->led2 = player >= 2) != 0 ) player -= 2;
    if( (cmd->led1 = player >= 1) != 0 ) player -= 1;
}

void ps3SetConnectionCallback( ps3_connection_callback_t cb )
{
    ps3_connection_cb = cb;
}

void ps3SetConnectionObjectCallback( void *object, ps3_connection_object_callback_t cb )
{
    ps3_connection_object_cb = cb;
    ps3_connection_object = object;
}

void ps3SetEventCallback( ps3_event_callback_t cb )
{
    ps3_event_cb = cb;
}

void ps3SetEventObjectCallback( void *object, ps3_event_object_callback_t cb )
{
    ps3_event_object_cb = cb;
    ps3_event_object = object;
}

void ps3SetDebugPrintCallback( void (*cb)(const char *) )
{
    ps3_debug_print = cb;
}

void ps3SetBluetoothMacAddress( const uint8_t *mac )
{
    /*
     * On Raspberry Pi (Broadcom/Cypress BT chips), we can change the BD_ADDR
     * at runtime via a vendor-specific HCI command.
     *
     * Unlike ESP32, there is NO base_mac offset — the mac parameter
     * is used directly as the desired Bluetooth address.
     *
     * Call this BEFORE ps3Init(). The change does not persist across reboots.
     */

    /* BCM vendor-specific: OGF=0x3F, OCF=0x0001 */
    #define BCM_OGF  0x3F
    #define BCM_OCF  0x0001

    int dev_id = hci_get_route(NULL);
    if (dev_id < 0) {
        PS3_LOGE(PS3_TAG, "ps3SetBluetoothMacAddress: no HCI device found");
        return;
    }

    int dd = hci_open_dev(dev_id);
    if (dd < 0) {
        PS3_LOGE(PS3_TAG, "ps3SetBluetoothMacAddress: hci_open_dev failed: %s", strerror(errno));
        return;
    }

    /* bdaddr_t stores bytes in reverse order compared to uint8_t[6] */
    bdaddr_t bdaddr;
    for (int i = 0; i < 6; i++) {
        bdaddr.b[5 - i] = mac[i];
    }

    char addr_str[18];
    ba2str(&bdaddr, addr_str);
    PS3_LOGI(PS3_TAG, "Setting BD_ADDR to %s via BCM vendor command", addr_str);

    /* Send vendor-specific HCI command to change BD_ADDR */
    if (hci_send_cmd(dd, BCM_OGF, BCM_OCF, 6, bdaddr.b) < 0) {
        PS3_LOGE(PS3_TAG, "ps3SetBluetoothMacAddress: hci_send_cmd failed: %s", strerror(errno));
        hci_close_dev(dd);
        return;
    }

    /* Brief pause for the firmware to process */
    usleep(100000); /* 100ms */

    /* Reset the adapter so the new address takes effect */
    if (ioctl(dd, HCIDEVDOWN, dev_id) < 0) {
        PS3_LOGW(PS3_TAG, "HCIDEVDOWN failed: %s", strerror(errno));
    }
    usleep(100000);
    if (ioctl(dd, HCIDEVUP, dev_id) < 0) {
        PS3_LOGW(PS3_TAG, "HCIDEVUP failed: %s", strerror(errno));
    }
    usleep(100000);

    hci_close_dev(dd);
    PS3_LOGI(PS3_TAG, "BD_ADDR changed successfully (non-persistent, resets on reboot)");

    #undef BCM_OGF
    #undef BCM_OCF
}


/********************************************************************************/
/*                      L O C A L    F U N C T I O N S                          */
/********************************************************************************/

void ps3_connect_event( uint8_t is_connected )
{
    if(is_connected){
        ps3Enable();
    }else{
        is_active = false;
        controller_type = ps3_controller_ds3;

        if(ps3_connection_cb != NULL)
        {
            ps3_connection_cb( is_active );
        }

        if(ps3_connection_object_cb != NULL && ps3_connection_object != NULL)
        {
            ps3_connection_object_cb( ps3_connection_object, is_active );
        }
    }
}


void ps3_packet_event( ps3_t ps3, ps3_event_t event )
{
    controller_type = ps3.controller_type;

    if(is_active){
        if(ps3_event_cb != NULL)
        {
            ps3_event_cb( ps3, event );
        }

        if(ps3_event_object_cb != NULL && ps3_event_object != NULL)
        {
            ps3_event_object_cb( ps3_event_object, ps3, event );
        }
    }else{
        is_active = true;

        if(ps3_connection_cb != NULL)
        {
            ps3_connection_cb( is_active );
        }

        if(ps3_connection_object_cb != NULL && ps3_connection_object != NULL)
        {
            ps3_connection_object_cb( ps3_connection_object, is_active );
        }
    }
}
