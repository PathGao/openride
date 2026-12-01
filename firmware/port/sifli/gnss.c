/* hal_uart_gnss (FIRMWARE §7.1). The UART named by OPENRIDE_GNSS_UART (empty on the dev board until the LC29H
 * arrives) and the replay source: NMEA bytes Tools/frame_viewer sends over the mirror link. Both feed the same
 * callback, so the gnss thread does not know which one it is reading. Supply and reset are the GNSS_PWR and GNSS_RST
 * rows of board_pins.def; 1PPS is not written yet. */
#include <rtthread.h>
#include <rtdevice.h>
#include <string.h>
#include "hal_uart_gnss.h"
#include "port.h"
#include "board_pins.h"

static hal_gnss_rx_fn on_rx;
static rt_device_t uart;

static rt_err_t rx_ind(rt_device_t dev, rt_size_t size)   /* interrupt context: hand over, parse in the thread */
{
    static uint8_t buf[256];
    rt_size_t n;
    while ((n = rt_device_read(dev, 0, buf, sizeof buf)) > 0)
        if (on_rx) on_rx(buf, n, rt_tick_get_millisecond());
    return RT_EOK;
}

bool hal_gnss_open(uint32_t baud, hal_gnss_rx_fn fn)
{
    on_rx = fn;
    const char *name = OPENRIDE_GNSS_UART;
    if (!name[0] || !(uart = rt_device_find(name))) return false;
    struct serial_configure cfg = RT_SERIAL_CONFIG_DEFAULT;
    cfg.baud_rate = baud;
    rt_device_control(uart, RT_DEVICE_CTRL_CONFIG, &cfg);
    if (rt_device_open(uart, RT_DEVICE_FLAG_DMA_RX) != RT_EOK) {
        uart = NULL;
        return false;
    }
    rt_device_set_rx_indicate(uart, rx_ind);
    return true;
}

void hal_gnss_power(bool on) { bp_out(BP_GNSS_PWR, on); }
void hal_gnss_reset(bool held) { bp_out(BP_GNSS_RST, !held); }

int hal_gnss_write(const void *b, size_t n) { return uart ? (int)rt_device_write(uart, 0, b, n) : -1; }

void port_gnss_replay(const uint8_t *b, size_t n)
{
    if (on_rx) on_rx(b, n, rt_tick_get_millisecond());
}
