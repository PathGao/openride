/* CherryUSB configuration for openride (device only, MUSB on SF32LB52). Values from the SDK's
 * example/cherryusb/device/msc/sdcard_disk/src/usb_config.h. CONFIG_USBDEV_REQUEST_BUFFER_LEN and
 * CONFIG_USBDEV_MSC_MAX_BUFSIZE come from Kconfig (proj.conf). The host values are only there because the
 * SiFli glue includes usbh_core.h. */
#ifndef CHERRYUSB_CONFIG_H
#define CHERRYUSB_CONFIG_H
#include <rtthread.h>

#define CONFIG_USB_PRINTF(...) rt_kprintf(__VA_ARGS__)
#ifndef CONFIG_USB_DBG_LEVEL
#define CONFIG_USB_DBG_LEVEL USB_DBG_WARNING
#endif
#define CONFIG_USB_ALIGN_SIZE 4
#define USB_NOCACHE_RAM_SECTION __attribute__((section(".noncacheable")))

#define CONFIG_USBDEV_ADVANCE_DESC
#define CONFIG_USBDEV_MAX_BUS 1

#define CONFIG_USBDEV_MSC_MAX_LUN 1
#define CONFIG_USBDEV_MSC_MANUFACTURER_STRING "OpenRide"
#define CONFIG_USBDEV_MSC_PRODUCT_STRING "OpenRide"
#define CONFIG_USBDEV_MSC_VERSION_STRING "0.01"
#define CONFIG_USBDEV_MSC_THREAD          /* card I/O in a thread, not in the USB interrupt */
#define CONFIG_USBDEV_MSC_PRIO 17         /* the fs thread's priority (FIRMWARE §3.2): below the BT stack */
#define CONFIG_USBDEV_MSC_STACKSIZE 2048

#define CONFIG_USBHOST_MAX_RHPORTS 1
#define CONFIG_USBHOST_MAX_EXTHUBS 0
#define CONFIG_USBHOST_MAX_EHPORTS 4
#define CONFIG_USBHOST_MAX_INTERFACES 8
#define CONFIG_USBHOST_MAX_INTF_ALTSETTINGS 2
#define CONFIG_USBHOST_MAX_ENDPOINTS 4
#define CONFIG_USBHOST_DEV_NAMELEN 16
#define CONFIG_USBHOST_MAX_BUS 1

#define CONFIG_USB_MUSB_EP_NUM 8
#define CONFIG_USB_MUSB_PIPE_NUM 8
#define CONFIG_USB_MUSB_SIFLI
#define usb_phyaddr2ramaddr(addr) (addr)
#define usb_ramaddr2phyaddr(addr) (addr)

#endif
