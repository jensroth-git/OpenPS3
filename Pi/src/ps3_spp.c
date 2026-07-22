#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <bluetooth/bluetooth.h>
#include <bluetooth/hci.h>
#include <bluetooth/hci_lib.h>
#include <bluetooth/rfcomm.h>

#include "ps3.h"
#include "ps3_int.h"
#include "ps3_log.h"

#define PS3_TAG "PS3_SPP"
#define PS3_DEVICE_NAME "PS3 Host"

/********************************************************************************/
/*                         L O C A L    V A R I A B L E S */
/********************************************************************************/

static int hci_fd = -1;
static int rfcomm_fd = -1;

/********************************************************************************/
/*                      P U B L I C    F U N C T I O N S */
/********************************************************************************/

void ps3_spp_init(void) {
  /* 1. Open the local HCI device */
  int dev_id = hci_get_route(NULL);
  if (dev_id < 0) {
    PS3_LOGE(PS3_TAG, "hci_get_route failed: %s", strerror(errno));
    return;
  }

  hci_fd = hci_open_dev(dev_id);
  if (hci_fd < 0) {
    PS3_LOGE(PS3_TAG, "hci_open_dev(%d) failed: %s", dev_id, strerror(errno));
    return;
  }

  /* 2. Set device name */
  if (hci_write_local_name(hci_fd, PS3_DEVICE_NAME, 0) < 0) {
    PS3_LOGW(PS3_TAG, "hci_write_local_name failed: %s", strerror(errno));
  }

  /* 3. Make connectable but not discoverable (SCAN_PAGE = 0x02) */
  uint8_t scan_mode = SCAN_PAGE;
  if (hci_send_cmd(hci_fd, OGF_HOST_CTL, OCF_WRITE_SCAN_ENABLE, 1, &scan_mode) <
      0) {
    PS3_LOGW(PS3_TAG, "write_scan_enable failed: %s", strerror(errno));
  }

  PS3_LOGI(PS3_TAG, "HCI device %d configured as \"%s\"", dev_id,
           PS3_DEVICE_NAME);

  /* 4. Open RFCOMM listening socket (SPP server)
     The PS3 controller probes for SPP during reconnection.
     We just need to listen — we don't need to accept. */
  rfcomm_fd = socket(AF_BLUETOOTH, SOCK_STREAM, BTPROTO_RFCOMM);
  if (rfcomm_fd < 0) {
    PS3_LOGW(PS3_TAG, "RFCOMM socket() failed: %s", strerror(errno));
    return;
  }

  struct sockaddr_rc addr;
  memset(&addr, 0, sizeof(addr));
  addr.rc_family = AF_BLUETOOTH;
  addr.rc_bdaddr = *BDADDR_ANY;
  addr.rc_channel = 1;

  if (bind(rfcomm_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    PS3_LOGW(PS3_TAG, "RFCOMM bind() failed: %s", strerror(errno));
    close(rfcomm_fd);
    rfcomm_fd = -1;
    return;
  }

  if (listen(rfcomm_fd, 1) < 0) {
    PS3_LOGW(PS3_TAG, "RFCOMM listen() failed: %s", strerror(errno));
    close(rfcomm_fd);
    rfcomm_fd = -1;
    return;
  }

  PS3_LOGI(PS3_TAG, "RFCOMM/SPP server listening on channel 1");
}

void ps3_spp_reassert_scan(void) {
  if (hci_fd < 0)
    return;
  uint8_t scan_mode = SCAN_PAGE;
  if (hci_send_cmd(hci_fd, OGF_HOST_CTL, OCF_WRITE_SCAN_ENABLE, 1, &scan_mode) <
      0) {
    PS3_LOGW(PS3_TAG, "re-assert scan failed: %s", strerror(errno));
  } else {
    PS3_LOGI(PS3_TAG, "Page scan re-asserted");
  }
}

void ps3_spp_deinit(void) {
  if (rfcomm_fd >= 0) {
    close(rfcomm_fd);
    rfcomm_fd = -1;
  }

  if (hci_fd >= 0) {
    hci_close_dev(hci_fd);
    hci_fd = -1;
  }

  PS3_LOGI(PS3_TAG, "SPP deinitialized");
}
