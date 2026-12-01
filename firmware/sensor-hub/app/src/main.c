/* Sensor hub firmware (docs/SENSOR-HUB.md §4): the UART link to the main controller, one hub thread that owns
 * hub.c, and the ANT and BLE ports. The UART is the devicetree's openride,hub-uart with hardware flow control. */
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/poweroff.h>
#include <zephyr/sys/ring_buffer.h>
#include "hub_wire.h"
#include "port.h"

#define TICK_MS 250

static const struct device *const uart = DEVICE_DT_GET(DT_CHOSEN(openride_hub_uart));
#if DT_NODE_HAS_PROP(DT_PATH(zephyr_user), wake_gpios)
static const struct gpio_dt_spec wake = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), wake_gpios);
#endif

K_MSGQ_DEFINE(evq, sizeof(port_ev_t), 32, 4);
RING_BUF_DECLARE(rx_ring, 2048);
static atomic_t uart_pending, overflow;
hub_t port_hub;

uint32_t port_now(void) { return k_uptime_get_32(); }

bool port_post(const port_ev_t *e)
{
    if (!k_msgq_put(&evq, e, K_NO_WAIT)) return true;
    atomic_inc(&overflow);
    return false;
}

static void uart_isr(const struct device *dev, void *user)
{
    while (uart_irq_update(dev) && uart_irq_rx_ready(dev)) {
        uint8_t b[32];
        int n = uart_fifo_read(dev, b, sizeof b);
        if (n <= 0) break;
        if (ring_buf_put(&rx_ring, b, (uint32_t)n) < (uint32_t)n) atomic_inc(&overflow);
    }
    if (atomic_cas(&uart_pending, 0, 1)) {
        port_ev_t e = { .kind = EV_UART };
        if (!port_post(&e)) atomic_set(&uart_pending, 0);
    }
}

static void io_send(void *ctx, const openride_hub_HubMsg *m)
{
    static uint8_t f[HUB_WIRE_MAX];
    size_t n = hub_wire_hub(m, f, sizeof f);
    for (size_t i = 0; i < n; i++) uart_poll_out(uart, f[i]);   /* blocks on CTS; ~30 bytes per reading at 1 Mbaud */
}

static void io_power_off(void *ctx)
{
    k_sleep(K_MSEC(5));                            /* let the Result leave the FIFO */
#if DT_NODE_HAS_PROP(DT_PATH(zephyr_user), wake_gpios)
    gpio_pin_configure_dt(&wake, GPIO_INPUT);
    gpio_pin_interrupt_configure_dt(&wake, GPIO_INT_LEVEL_ACTIVE);   /* RX going low wakes System OFF */
#endif
    sys_poweroff();
}

static openride_hub_ResetReason reset_reason(void)
{
    uint32_t c = 0;
    if (hwinfo_get_reset_cause(&c)) return openride_hub_ResetReason_RESET_REASON_UNSPECIFIED;
    hwinfo_clear_reset_cause();
    if (c & RESET_LOW_POWER_WAKE) return openride_hub_ResetReason_RESET_WAKE;
    if (c & RESET_WATCHDOG) return openride_hub_ResetReason_RESET_WATCHDOG;
    if (c & RESET_SOFTWARE) return openride_hub_ResetReason_RESET_SOFTWARE;
    if (c & RESET_PIN) return openride_hub_ResetReason_RESET_PIN;
    return openride_hub_ResetReason_RESET_POWER_ON;
}

static void fault(openride_hub_FaultCode code, int32_t detail)
{
    openride_hub_HubMsg m = openride_hub_HubMsg_init_zero;
    m.which_body = openride_hub_HubMsg_fault_tag;
    m.body.fault.code = code;
    m.body.fault.detail = detail;
    io_send(NULL, &m);
}

static void tick(struct k_timer *t)
{
    port_ev_t e = { .kind = EV_TICK };
    port_post(&e);
}
K_TIMER_DEFINE(tick_timer, tick, NULL);

static void drain_uart(hub_rx_t *rx)
{
    atomic_set(&uart_pending, 0);
    uint8_t b[64];
    uint32_t n;
    while ((n = ring_buf_get(&rx_ring, b, sizeof b))) {
        for (uint32_t i = 0; i < n; i++) {
            if (!hub_rx_byte(rx, b[i]) || rx->type != HUB_FRAME_MSG) continue;
            static openride_hub_MainMsg m;
            m = (openride_hub_MainMsg)openride_hub_MainMsg_init_zero;
            if (hub_wire_read_main(rx->buf, rx->len, &m)) hub_main(&port_hub, &m, port_now());
            else rx->bad++;
        }
    }
}

int main(void)
{
    static const hub_io_t io = { NULL, io_send, ant_port_key, ant_port_open, ant_port_close,
                                 ble_port_scan, ble_port_connect, ble_port_disconnect, io_power_off };
    static hub_rx_t rx;
    hub_rx_init(&rx);
    if (!device_is_ready(uart)) return 0;
    bool ant_ok = ant_port_init();
    bool ble_ok = ble_port_init();
    hub_init(&port_hub, &io, ant_ok, reset_reason());
    uart_irq_callback_user_data_set(uart, uart_isr, NULL);
    uart_irq_rx_enable(uart);
    hub_start(&port_hub, port_now());
    if (!ant_ok) fault(openride_hub_FaultCode_FAULT_ANT_STACK, 0);
    if (!ble_ok) fault(openride_hub_FaultCode_FAULT_BLE_STACK, 0);
    k_timer_start(&tick_timer, K_MSEC(TICK_MS), K_MSEC(TICK_MS));

    uint32_t bad_reported = 0;
    for (;;) {
        port_ev_t e;
        k_msgq_get(&evq, &e, K_FOREVER);
        switch (e.kind) {
        case EV_UART: drain_uart(&rx); break;
        case EV_TICK:
            hub_tick(&port_hub, port_now());
            if (rx.bad != bad_reported) { fault(openride_hub_FaultCode_FAULT_FRAME, (int32_t)(rx.bad - bad_reported)); bad_reported = rx.bad; }
            if (atomic_get(&overflow)) fault(openride_hub_FaultCode_FAULT_OVERFLOW, (int32_t)atomic_set(&overflow, 0));
            break;
        case EV_ANT: ant_port_event(&e); break;
        default: ble_port_event(&e); break;
        }
    }
}
