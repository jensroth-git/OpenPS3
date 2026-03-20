#ifndef PS3_INT_H
#define PS3_INT_H

#include <stdint.h>
#include <stdbool.h>
#include "ps3.h"

/** Size of the output report buffer for the Dualshock and Navigation controllers */
#define PS3_REPORT_BUFFER_SIZE 48
#define PS3_HID_BUFFER_SIZE    50

/********************************************************************************/
/*                         S H A R E D   T Y P E S                              */
/********************************************************************************/

enum hid_cmd_code {
    hid_cmd_code_set_report   = 0x50,
    hid_cmd_code_type_output  = 0x02,
    hid_cmd_code_type_feature = 0x03
};

enum hid_cmd_identifier {
    hid_cmd_identifier_ps3_enable  = 0xf4,
    hid_cmd_identifier_ps3_control = 0x01
};


typedef struct {
  uint8_t code;
  uint8_t identifier;
  uint8_t data[PS3_REPORT_BUFFER_SIZE];

} hid_cmd_t;

enum ps3_control_packet_index {
    ps3_control_packet_index_rumble_right_duration = 1,
    ps3_control_packet_index_rumble_right_intensity = 2,
    ps3_control_packet_index_rumble_left_duration = 3,
    ps3_control_packet_index_rumble_left_intensity = 4,

    ps3_control_packet_index_leds = 9,
    ps3_control_packet_index_led4_arguments = 10,
    ps3_control_packet_index_led3_arguments = 15,
    ps3_control_packet_index_led2_arguments = 20,
    ps3_control_packet_index_led1_arguments = 25
};

enum ps3_led_mask {
    ps3_led_mask_led1 = 1 << 1,
    ps3_led_mask_led2 = 1 << 2,
    ps3_led_mask_led3 = 1 << 3,
    ps3_led_mask_led4 = 1 << 4,
};


/********************************************************************************/
/*                     C A L L B A C K   F U N C T I O N S                      */
/********************************************************************************/

void ps3_connect_event(uint8_t is_connected);
void ps3_packet_event( ps3_t ps3, ps3_event_t event );


/********************************************************************************/
/*                      P A R S E R   F U N C T I O N S                         */
/********************************************************************************/

void ps3_parse_packet( uint8_t *packet, uint16_t len );
ps3_controller_type_t ps3_parse_controller_type( uint8_t *packet, uint16_t len );

/* Optional debug output - set via ps3SetDebugPrintCallback() */
extern void (*ps3_debug_print)(const char *);


/********************************************************************************/
/*                          S P P   F U N C T I O N S                           */
/********************************************************************************/

void ps3_spp_init();
void ps3_spp_deinit();


/********************************************************************************/
/*                        L 2 C A P   F U N C T I O N S                         */
/********************************************************************************/

void ps3_l2cap_init_services();
void ps3_l2cap_deinit_services();
void ps3_l2cap_send_hid( hid_cmd_t *hid_cmd, uint8_t len );
void ps3_l2cap_on_acl_disconnected(void);
ps3_controller_type_t ps3_l2cap_get_controller_type(void);

#endif
