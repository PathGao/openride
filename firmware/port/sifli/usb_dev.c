/* USB device on the dev board (FIRMWARE §5.6, §10.3). Full-speed USB does one thing at a time:
 * default build = CDC ACM screen mirror (frames out, keys and replay NMEA in, mirror.h);
 * OPENRIDE_USB_MSC = mass storage of the data partition through the patched usbd_msc.c.
 * Descriptors follow the SDK's CherryUSB examples. VID/PID are CherryUSB's test IDs (dev only). */
#include <rtthread.h>
#include <string.h>
#include "bf0_hal.h"
#include "usbd_core.h"
#include "hal_usb_msc.h"
#include "port.h"
#ifdef OPENRIDE_USB_MSC
#include "usbd_msc.h"
#include "hal_block.h"
#include "storage.h"
#else
#include "usbd_cdc_acm.h"
#include "mirror.h"
#endif

#define USBD_VID 0x38f4
#define USBD_PID 0xFFFF
#define USBD_MAX_POWER 100
#define MPS 64

static const uint8_t device_quality_descriptor[] = { 0x0a, USB_DESCRIPTOR_TYPE_DEVICE_QUALIFIER, 0x00, 0x02, 0x00,
                                                     0x00, 0x00, 0x40, 0x00, 0x00 };

#ifdef OPENRIDE_USB_MSC
#define MSC_IN_EP 0x81
#define MSC_OUT_EP 0x02
static const uint8_t device_descriptor[] = { USB_DEVICE_DESCRIPTOR_INIT(USB_2_0, 0x00, 0x00, 0x00, USBD_VID, USBD_PID, 0x0200, 0x01) };
static const uint8_t config_descriptor[] = {
    USB_CONFIG_DESCRIPTOR_INIT(9 + MSC_DESCRIPTOR_LEN, 0x01, 0x01, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
    MSC_DESCRIPTOR_INIT(0x00, MSC_OUT_EP, MSC_IN_EP, MPS, 0x02),
};
#define PRODUCT "OpenRide disk"
#else
#define CDC_IN_EP 0x81
#define CDC_OUT_EP 0x02
#define CDC_INT_EP 0x83
static const uint8_t device_descriptor[] = { USB_DEVICE_DESCRIPTOR_INIT(USB_2_0, 0xEF, 0x02, 0x01, USBD_VID, USBD_PID, 0x0100, 0x01) };
static const uint8_t config_descriptor[] = {
    USB_CONFIG_DESCRIPTOR_INIT(9 + CDC_ACM_DESCRIPTOR_LEN, 0x02, 0x01, USB_CONFIG_BUS_POWERED, USBD_MAX_POWER),
    CDC_ACM_DESCRIPTOR_INIT(0x00, CDC_INT_EP, CDC_OUT_EP, CDC_IN_EP, MPS, 0x02),
};
#define PRODUCT "OpenRide mirror"
#endif

static const char *strings[] = { (const char[]){ 0x09, 0x04 }, "openride", PRODUCT, "0001" };
static const uint8_t *dev_cb(uint8_t speed) { return device_descriptor; }
static const uint8_t *cfg_cb(uint8_t speed) { return config_descriptor; }
static const uint8_t *qual_cb(uint8_t speed) { return device_quality_descriptor; }
static const char *str_cb(uint8_t speed, uint8_t i) { return i < 4 ? strings[i] : NULL; }
static const struct usb_descriptor descriptor = {
    .device_descriptor_callback = dev_cb,
    .config_descriptor_callback = cfg_cb,
    .device_quality_descriptor_callback = qual_cb,
    .string_descriptor_callback = str_cb,
};

static hal_usb_fn on_usb;

#ifdef OPENRIDE_USB_MSC
static struct usbd_interface intf0;
extern void usbd_msc_set_ready(uint8_t busid, bool ready, bool present);   /* port/sifli/cherryusb/usbd_msc.c */

static void usbd_event(uint8_t busid, uint8_t event)
{
    if (!on_usb) return;
    if (event == USBD_EVENT_CONFIGURED) on_usb(HAL_USB_CONFIGURED);
    else if (event == USBD_EVENT_SUSPEND) on_usb(HAL_USB_SUSPEND);
    else if (event == USBD_EVENT_DISCONNECTED) on_usb(HAL_USB_DISCONNECTED);
}

void usbd_msc_get_cap(uint8_t busid, uint8_t lun, uint32_t *block_num, uint32_t *block_size)
{
    *block_num = hal_block_count(HAL_PART_DATA);
    *block_size = 512;
}

int usbd_msc_sector_read(uint8_t busid, uint8_t lun, uint32_t sector, uint8_t *buf, uint32_t length)
{
    uint32_t abs;   /* hal_block already offsets into the partition; storage_msc_lba is the range check */
    if (storage_msc_lba(0, hal_block_count(HAL_PART_DATA), sector, length / 512, &abs)) return -1;
    return hal_block_read(HAL_PART_DATA, abs, buf, length / 512);
}

int usbd_msc_sector_write(uint8_t busid, uint8_t lun, uint32_t sector, uint8_t *buf, uint32_t length)
{
    uint32_t abs;
    if (storage_msc_lba(0, hal_block_count(HAL_PART_DATA), sector, length / 512, &abs)) return -1;
    return hal_block_write(HAL_PART_DATA, abs, buf, length / 512);
}

/* The fs thread starts USB here, once its callback is set: a CONFIGURED edge before that would be lost. */
void hal_usb_msc_start(hal_usb_fn fn)
{
    on_usb = fn;
    usbd_desc_register(0, &descriptor);
    usbd_add_interface(0, usbd_msc_init_intf(0, &intf0, MSC_OUT_EP, MSC_IN_EP));
    usbd_initialize(0, (uintptr_t)USBC_BASE, usbd_event);
}
void port_usb_start(void) {}   /* the mirror display has no link in this build */
void hal_usb_msc_set_ready(bool ready) { usbd_msc_set_ready(0, ready, true); }
void hal_usb_msc_set_present(bool present) { usbd_msc_set_ready(0, false, present); }
bool hal_usb_msc_popup(void) { return usbd_msc_get_popup(0); }
bool port_cdc_open(void) { return false; }
void port_cdc_write(const void *b, size_t n) {}

#else /* CDC screen mirror */

static struct usbd_interface intf0, intf1;
static USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t rx_buf[MPS];
static struct rt_semaphore tx_done;
static struct rt_mutex tx_lock;
static volatile bool dtr, configured;
static mirror_in_t input;

static void on_packet(void *ctx, uint8_t type, const uint8_t *p, uint8_t len)
{
    if (type == MIRROR_IN_KEY && len == 2 && p[0] < 5) port_key(p[0], p[1] != 0);
    else if (type == MIRROR_IN_NMEA) port_gnss_replay(p, len);
}

static void usbd_event(uint8_t busid, uint8_t event)
{
    if (event == USBD_EVENT_CONFIGURED) {
        configured = true;
        usbd_ep_start_read(busid, CDC_OUT_EP, rx_buf, sizeof rx_buf);
    } else if (event == USBD_EVENT_DISCONNECTED || event == USBD_EVENT_RESET) {
        configured = dtr = false;
        rt_sem_release(&tx_done);      /* a writer waiting on a dead bus gives up */
    }
}

static void bulk_out(uint8_t busid, uint8_t ep, uint32_t n)
{
    mirror_in_feed(&input, rx_buf, n, on_packet, NULL);
    usbd_ep_start_read(busid, CDC_OUT_EP, rx_buf, sizeof rx_buf);
}

static void bulk_in(uint8_t busid, uint8_t ep, uint32_t n)
{
    if (n && n % MPS == 0) usbd_ep_start_write(busid, CDC_IN_EP, NULL, 0);   /* zero-length packet ends the transfer */
    else rt_sem_release(&tx_done);
}

static struct usbd_endpoint out_ep = { .ep_addr = CDC_OUT_EP, .ep_cb = bulk_out };
static struct usbd_endpoint in_ep = { .ep_addr = CDC_IN_EP, .ep_cb = bulk_in };

void usbd_cdc_acm_set_dtr(uint8_t busid, uint8_t intf, bool on) { dtr = on; }

void port_usb_start(void)
{
    static bool started;
    if (started) return;
    started = true;
    rt_sem_init(&tx_done, "cdc_tx", 0, RT_IPC_FLAG_FIFO);
    rt_mutex_init(&tx_lock, "cdc_tx", RT_IPC_FLAG_PRIO);
    usbd_desc_register(0, &descriptor);
    usbd_add_interface(0, usbd_cdc_acm_init_intf(0, &intf0));
    usbd_add_interface(0, usbd_cdc_acm_init_intf(0, &intf1));
    usbd_add_endpoint(0, &out_ep);
    usbd_add_endpoint(0, &in_ep);
    usbd_initialize(0, (uintptr_t)USBC_BASE, usbd_event);
}

bool port_cdc_open(void) { return configured && dtr; }

void port_cdc_write(const void *b, size_t n)
{
    if (!port_cdc_open()) return;
    rt_mutex_take(&tx_lock, RT_WAITING_FOREVER);
    const uint8_t *p = b;
    while (n && port_cdc_open()) {
        size_t k = n > 4096 ? 4096 : n;
        rt_sem_control(&tx_done, RT_IPC_CMD_RESET, RT_NULL);
        if (usbd_ep_start_write(0, CDC_IN_EP, p, k) < 0) break;
        if (rt_sem_take(&tx_done, rt_tick_from_millisecond(500)) != RT_EOK) break;   /* PC stopped reading */
        p += k;
        n -= k;
    }
    rt_mutex_release(&tx_lock);
}

/* No mass storage in the mirror build: the fs thread never sees a USB configuration. */
void hal_usb_msc_start(hal_usb_fn fn) { on_usb = fn; }
void hal_usb_msc_set_ready(bool ready) {}
void hal_usb_msc_set_present(bool present) {}
bool hal_usb_msc_popup(void) { return false; }
#endif
