#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <poll.h>
#include <sys/socket.h>

#include <bluetooth/bluetooth.h>
#include <bluetooth/l2cap.h>
#include <bluetooth/hci.h>
#include <bluetooth/hci_lib.h>

#include "ps3.h"
#include "ps3_int.h"
#include "ps3_log.h"

#define PS3_TAG "PS3_L2CAP"

#define PS3_PSM_HIDC 0x0011
#define PS3_PSM_HIDI 0x0013


/********************************************************************************/
/*                         L O C A L    V A R I A B L E S                       */
/********************************************************************************/

static int hidc_server_fd = -1;
static int hidi_server_fd = -1;
static int hidc_client_fd = -1;
static int hidi_client_fd = -1;

static bool is_connected = false;
static pthread_t bt_thread;
static volatile bool bt_thread_running = false;
static ps3_controller_type_t detected_controller_type = ps3_controller_ds3;
static bdaddr_t remote_addr;


/********************************************************************************/
/*              L O C A L    F U N C T I O N     P R O T O T Y P E S            */
/********************************************************************************/

static int  create_l2cap_server(uint16_t psm);
static void *bt_accept_loop(void *arg);
static ps3_controller_type_t detect_controller_type(bdaddr_t *addr);


/********************************************************************************/
/*                      P U B L I C    F U N C T I O N S                        */
/********************************************************************************/

void ps3_l2cap_init_services(void)
{
    hidc_server_fd = create_l2cap_server(PS3_PSM_HIDC);
    if (hidc_server_fd < 0) {
        PS3_LOGE(PS3_TAG, "Failed to create HIDC server (PSM 0x%04x)", PS3_PSM_HIDC);
        return;
    }
    PS3_LOGI(PS3_TAG, "HIDC server listening on PSM 0x%04x", PS3_PSM_HIDC);

    hidi_server_fd = create_l2cap_server(PS3_PSM_HIDI);
    if (hidi_server_fd < 0) {
        PS3_LOGE(PS3_TAG, "Failed to create HIDI server (PSM 0x%04x)", PS3_PSM_HIDI);
        close(hidc_server_fd);
        hidc_server_fd = -1;
        return;
    }
    PS3_LOGI(PS3_TAG, "HIDI server listening on PSM 0x%04x", PS3_PSM_HIDI);

    bt_thread_running = true;
    if (pthread_create(&bt_thread, NULL, bt_accept_loop, NULL) != 0) {
        PS3_LOGE(PS3_TAG, "Failed to create BT thread: %s", strerror(errno));
        bt_thread_running = false;
        close(hidc_server_fd); hidc_server_fd = -1;
        close(hidi_server_fd); hidi_server_fd = -1;
        return;
    }
    pthread_detach(bt_thread);
}


void ps3_l2cap_deinit_services(void)
{
    bt_thread_running = false;

    if (hidc_client_fd >= 0) { close(hidc_client_fd); hidc_client_fd = -1; }
    if (hidi_client_fd >= 0) { close(hidi_client_fd); hidi_client_fd = -1; }
    if (hidc_server_fd >= 0) { close(hidc_server_fd); hidc_server_fd = -1; }
    if (hidi_server_fd >= 0) { close(hidi_server_fd); hidi_server_fd = -1; }

    is_connected = false;
}


void ps3_l2cap_on_acl_disconnected(void)
{
    if (hidc_client_fd >= 0) { close(hidc_client_fd); hidc_client_fd = -1; }
    if (hidi_client_fd >= 0) { close(hidi_client_fd); hidi_client_fd = -1; }

    if (is_connected) {
        is_connected = false;
        ps3_connect_event(0);
    }
}


void ps3_l2cap_send_hid(hid_cmd_t *hid_cmd, uint8_t len)
{
    if (hidc_client_fd < 0) {
        PS3_LOGE(PS3_TAG, "No HIDC connection, cannot send");
        return;
    }

    uint16_t total = len + 2; /* code + identifier + data[len] */
    ssize_t written = write(hidc_client_fd, hid_cmd, total);

    if (written < 0) {
        PS3_LOGE(PS3_TAG, "send_hid write failed: %s", strerror(errno));
    } else {
        PS3_LOGI(PS3_TAG, "send_hid: sent %zd bytes", written);
    }
}


/********************************************************************************/
/*                      L O C A L    F U N C T I O N S                          */
/********************************************************************************/

static int create_l2cap_server(uint16_t psm)
{
    int fd = socket(AF_BLUETOOTH, SOCK_SEQPACKET, BTPROTO_L2CAP);
    if (fd < 0) {
        PS3_LOGE(PS3_TAG, "socket() failed: %s", strerror(errno));
        return -1;
    }

    struct sockaddr_l2 addr;
    memset(&addr, 0, sizeof(addr));
    addr.l2_family = AF_BLUETOOTH;
    addr.l2_bdaddr = *BDADDR_ANY;
    addr.l2_psm = htobs(psm);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        PS3_LOGE(PS3_TAG, "bind(PSM 0x%04x) failed: %s", psm, strerror(errno));
        close(fd);
        return -1;
    }

    /* PS3 controller doesn't authenticate — set security to low */
    struct bt_security sec;
    memset(&sec, 0, sizeof(sec));
    sec.level = BT_SECURITY_LOW;
    if (setsockopt(fd, SOL_BLUETOOTH, BT_SECURITY, &sec, sizeof(sec)) < 0) {
        PS3_LOGW(PS3_TAG, "setsockopt BT_SECURITY failed: %s", strerror(errno));
    }

    if (listen(fd, 1) < 0) {
        PS3_LOGE(PS3_TAG, "listen(PSM 0x%04x) failed: %s", psm, strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}


static ps3_controller_type_t detect_controller_type(bdaddr_t *addr)
{
    char name[248] = {0};
    int dev_id = hci_get_route(NULL);
    if (dev_id < 0) return ps3_controller_ds3;

    int dd = hci_open_dev(dev_id);
    if (dd < 0) return ps3_controller_ds3;

    /* Read remote device name (5 second timeout) */
    if (hci_read_remote_name(dd, addr, sizeof(name), name, 5000) < 0) {
        PS3_LOGW(PS3_TAG, "hci_read_remote_name failed: %s", strerror(errno));
        hci_close_dev(dd);
        return ps3_controller_ds3;
    }
    hci_close_dev(dd);

    PS3_LOGI(PS3_TAG, "Remote device name: \"%s\"", name);

    /* Nav: "Navigation Controller", DS3: "PLAYSTATION(R)3 Controller" */
    if (strstr(name, "Navigation") != NULL) {
        return ps3_controller_nav;
    }
    return ps3_controller_ds3;
}


ps3_controller_type_t ps3_l2cap_get_controller_type(void)
{
    return detected_controller_type;
}


static void *bt_accept_loop(void *arg)
{
    (void)arg;
    uint8_t buf[256];

    while (bt_thread_running) {

        /* --- Phase 1: Wait for both L2CAP connections --- */
        hidc_client_fd = -1;
        hidi_client_fd = -1;

        /* Accept HIDC first, then HIDI (controller opens HIDC before HIDI) */
        /* Use poll so we can bail if bt_thread_running goes false */
        while (bt_thread_running && (hidc_client_fd < 0 || hidi_client_fd < 0)) {
            struct pollfd fds[2];
            int nfds = 0;

            if (hidc_client_fd < 0) {
                fds[nfds].fd = hidc_server_fd;
                fds[nfds].events = POLLIN;
                nfds++;
            }
            if (hidi_client_fd < 0) {
                fds[nfds].fd = hidi_server_fd;
                fds[nfds].events = POLLIN;
                nfds++;
            }

            int ret = poll(fds, nfds, 500); /* 500ms timeout for shutdown check */
            if (ret <= 0) continue;

            for (int i = 0; i < nfds; i++) {
                if (!(fds[i].revents & POLLIN)) continue;

                struct sockaddr_l2 remote;
                socklen_t rlen = sizeof(remote);
                int client = accept(fds[i].fd, (struct sockaddr *)&remote, &rlen);
                if (client < 0) {
                    PS3_LOGE(PS3_TAG, "accept() failed: %s", strerror(errno));
                    continue;
                }

                char addr_str[18];
                ba2str(&remote.l2_bdaddr, addr_str);

                if (fds[i].fd == hidc_server_fd) {
                    hidc_client_fd = client;
                    remote_addr = remote.l2_bdaddr;
                    PS3_LOGI(PS3_TAG, "HIDC connected from %s", addr_str);
                } else {
                    hidi_client_fd = client;
                    PS3_LOGI(PS3_TAG, "HIDI connected from %s", addr_str);
                }
            }
        }

        if (!bt_thread_running) break;

        /* Both channels established — detect controller type via BT name */
        detected_controller_type = detect_controller_type(&remote_addr);
        is_connected = true;
        PS3_LOGI(PS3_TAG, "PS3 controller connected [%s] (both L2CAP channels up)",
                 detected_controller_type == ps3_controller_nav ? "Navigation" : "DualShock 3");
        ps3_connect_event(1);

        /* --- Phase 2: Read HID input reports from HIDI channel --- */
        while (bt_thread_running) {
            struct pollfd pfd;
            pfd.fd = hidi_client_fd;
            pfd.events = POLLIN;

            int ret = poll(&pfd, 1, 500);
            if (ret < 0) {
                PS3_LOGE(PS3_TAG, "poll() error: %s", strerror(errno));
                break;
            }
            if (ret == 0) continue; /* timeout, check running flag */

            if (pfd.revents & (POLLHUP | POLLERR)) {
                PS3_LOGI(PS3_TAG, "Controller disconnected (POLLHUP/ERR)");
                break;
            }

            if (pfd.revents & POLLIN) {
                ssize_t n = read(hidi_client_fd, buf, sizeof(buf));
                if (n <= 0) {
                    PS3_LOGI(PS3_TAG, "Controller disconnected (read=%zd)", n);
                    break;
                }
                if (n > 2) {
                    /*
                     * ESP32 Bluedroid delivers L2CAP data with 9 extra bytes
                     * of internal framing before the HID report fields.
                     * Linux L2CAP sockets give clean HID data: [0xA1][report].
                     * Pad with 9 bytes after the header so the parser's fixed
                     * indices (buttons@12, sticks@16, etc.) align correctly.
                     */
                    uint8_t padded[256 + 9];
                    padded[0] = buf[0];              /* keep 0xA1 header */
                    memset(padded + 1, 0, 9);        /* insert 9-byte gap */
                    memcpy(padded + 10, buf + 1, n - 1); /* rest of report */
                    ps3_parse_packet(padded, (uint16_t)(n + 9));
                }
            }
        }

        /* Cleanup connected sockets */
        if (hidc_client_fd >= 0) { close(hidc_client_fd); hidc_client_fd = -1; }
        if (hidi_client_fd >= 0) { close(hidi_client_fd); hidi_client_fd = -1; }

        if (is_connected) {
            is_connected = false;
            ps3_connect_event(0);
        }
    }

    return NULL;
}
