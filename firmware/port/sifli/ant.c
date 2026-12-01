/* hal_ant. The UART named by OPENRIDE_ANT_UART (empty on the dev board, which has no D52M). Supply and reset are the
 * ANT_PWR and ANT_RST rows of board_pins.def (57X: plain GPIOs, the TCA9535 is gone); sleep and suspend are not
 * written. */
#include <rtthread.h>
#include <rtdevice.h>
#include "hal_ant.h"
#include "board_pins.h"

#ifndef OPENRIDE_ANT_UART
#define OPENRIDE_ANT_UART ""
#endif

static hal_ant_rx_fn on_rx;
static rt_device_t uart;
static volatile uint32_t session;

static rt_err_t rx_ind(rt_device_t dev, rt_size_t size)
{
    static uint8_t buf[64];
    rt_size_t n;
    uint32_t s = session;
    while ((n = rt_device_read(dev, 0, buf, sizeof buf)) > 0)
        if (on_rx) on_rx(s, buf, n);
    return RT_EOK;
}

bool hal_ant_open(hal_ant_rx_fn fn)
{
    on_rx = fn;
    const char *name = OPENRIDE_ANT_UART;
    if (!name[0] || !(uart = rt_device_find(name))) return false;
    struct serial_configure cfg = RT_SERIAL_CONFIG_DEFAULT;
    cfg.baud_rate = 115200;            /* BR3..BR1 = 1-0-0 (D52 datasheet table 14) */
    rt_device_control(uart, RT_DEVICE_CTRL_CONFIG, &cfg);
    if (rt_device_open(uart, RT_DEVICE_FLAG_DMA_RX) != RT_EOK) {
        uart = NULL;
        return false;
    }
    rt_device_set_rx_indicate(uart, rx_ind);
    return true;
}

void hal_ant_power(bool on) { bp_out(BP_ANT_PWR, on); }
void hal_ant_reset(bool held) { bp_out(BP_ANT_RST, !held); }

void hal_ant_session(uint32_t s) { session = s; }

int hal_ant_write(const void *b, size_t n)
{
    if (!uart) return -1;
    return rt_device_write(uart, 0, b, n) == n ? 0 : -1;
}
