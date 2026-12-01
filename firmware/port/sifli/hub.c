/* hal_hub. The UART named by OPENRIDE_HUB_UART (Kconfig, empty on the dev board, which has no hub) at 1 Mbaud with
 * RTS/CTS (docs/SENSOR-HUB.md §3.1). Supply and reset are the HUB_PWR and HUB_RST rows of board_pins.def. */
#include <rtthread.h>
#include <rtdevice.h>
#include "hal_hub.h"
#include "board_pins.h"

#ifndef OPENRIDE_HUB_UART
#define OPENRIDE_HUB_UART ""
#endif

static hal_hub_rx_fn on_rx;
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

bool hal_hub_open(hal_hub_rx_fn fn)
{
    on_rx = fn;
    const char *name = OPENRIDE_HUB_UART;
    if (!name[0] || !(uart = rt_device_find(name))) return false;
    struct serial_configure cfg = RT_SERIAL_CONFIG_DEFAULT;
    cfg.baud_rate = 1000000;           /* proposal, to be measured on the board (docs/SENSOR-HUB.md §3.1, G1) */
    cfg.hwfc = 3;                      /* RTSE | CTSE (drv_usart.c shifts it to USART_CR3_RTSE_Pos) */
    cfg.bufsz = 1024;                  /* a burst of readings while the hub thread waits */
    rt_device_control(uart, RT_DEVICE_CTRL_CONFIG, &cfg);
    if (rt_device_open(uart, RT_DEVICE_FLAG_DMA_RX) != RT_EOK) {
        uart = NULL;
        return false;
    }
    rt_device_set_rx_indicate(uart, rx_ind);
    return true;
}

void hal_hub_power(bool on) { bp_out(BP_HUB_PWR, on); }
void hal_hub_reset(bool held) { bp_out(BP_HUB_RST, !held); }

void hal_hub_session(uint32_t s) { session = s; }

int hal_hub_write(const void *b, size_t n)
{
    if (!uart) return -1;
    return rt_device_write(uart, 0, b, n) == n ? 0 : -1;
}
