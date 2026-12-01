/* USB mass storage of the data partition, FIRMWARE §4 hal_usb_msc and §10.3. Events arrive in a USB driver
 * context: the callback posts them to the fs thread. The ready flag is true only in STO_EXPORTED. */
#ifndef OPENRIDE_HAL_USB_MSC_H
#define OPENRIDE_HAL_USB_MSC_H
#include <stdbool.h>

typedef enum { HAL_USB_CONFIGURED, HAL_USB_SUSPEND, HAL_USB_DISCONNECTED, HAL_USB_EJECTED } hal_usb_event_t;
typedef void (*hal_usb_fn)(hal_usb_event_t e);

void hal_usb_msc_start(hal_usb_fn on_event);
void hal_usb_msc_set_ready(bool ready);
void hal_usb_msc_set_present(bool present);   /* false: answer MEDIUM NOT PRESENT */
bool hal_usb_msc_popup(void);                 /* the computer ejected the disk; polled every 200 ms in EXPORTED */

#endif
