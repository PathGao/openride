/* hub_io_t's ANT half over sdk-ant's libant (ant_interface.h). Network 0 carries the ANT+ key from SetAntKey.
 * Broadcasts come out in the flagged extended format with the channel id and RSSI (ANT_LIB_CONFIG). */
#include <string.h>
#include <zephyr/kernel.h>
#include "ant_error.h"
#include "ant_init.h"
#include "ant_interface.h"
#include "ant_parameters.h"
#include "port.h"

BUILD_ASSERT(MESG_BUFFER_SIZE <= PORT_ANT_MSG, "port_ev_t too small for an ANT message");
BUILD_ASSERT(HUB_ANT_CHANNELS <= CONFIG_ANT_TOTAL_CHANNELS_ALLOCATED, "hub.h uses more ANT channels than allocated");

#define ANT_PLUS_FREQ 57             /* 2457 MHz */

static void on_ant(ant_evt_t *e)     /* ANT work queue thread */
{
    port_ev_t p = { .kind = EV_ANT };
    p.u.ant.ch = e->channel;
    p.u.ant.event = e->event;
    memcpy(p.u.ant.msg, e->message.aucMessage, MESG_BUFFER_SIZE);
    port_post(&p);
}

bool ant_port_init(void)
{
    if (ant_init() || ant_cb_register(on_ant)) return false;
    return !ant_lib_config_set(ANT_LIB_CONFIG_MESG_OUT_INC_DEVICE_ID | ANT_LIB_CONFIG_MESG_OUT_INC_RSSI);
}

bool ant_port_key(void *ctx, const uint8_t key[8]) { return !ant_network_address_set(0, key); }

bool ant_port_open(void *ctx, uint8_t ch, const hub_ant_cfg_t *c)
{
    bool ok = !ant_channel_assign(ch, CHANNEL_TYPE_SLAVE, 0, 0);
    if (!ok) return false;
    ok = !ant_channel_id_set(ch, c->id.num, c->id.type, c->id.trans) && !ant_channel_period_set(ch, c->period) &&
         !ant_channel_radio_freq_set(ch, ANT_PLUS_FREQ) && !ant_channel_search_timeout_set(ch, c->search_timeout);
    for (uint8_t i = 0; ok && i < c->n_exclude; i++) {
        uint8_t d[4] = { (uint8_t)c->exclude[i].num, (uint8_t)(c->exclude[i].num >> 8), c->exclude[i].type, c->exclude[i].trans };
        ok = !ant_id_list_add(ch, d, i);
    }
    if (ok && c->n_exclude) ok = !ant_id_list_config(ch, c->n_exclude, 1);
    if (ok) ok = !ant_channel_open_with_offset(ch, 0);
    if (!ok) ant_channel_unassign(ch);
    return ok;
}

/* A close the stack refuses (the channel closed by itself a moment ago) still ends in EVENT_CHANNEL_CLOSED. */
void ant_port_close(void *ctx, uint8_t ch) { ant_channel_close(ch); }

void ant_port_event(const port_ev_t *p)
{
    const uint8_t *m = p->u.ant.msg;               /* size, id, channel, payload... */
    uint8_t ch = p->u.ant.ch;
    uint32_t now = port_now();
    switch (p->u.ant.event) {
    case EVENT_RX: {
        if (m[1] != MESG_BROADCAST_DATA_ID && m[1] != MESG_ACKNOWLEDGED_DATA_ID) return;
        hub_ant_id_t id = { 0 };
        int8_t rssi = 0;
        const uint8_t *x = m + 3 + 8;                /* flag byte, then the fields it announces */
        if (m[0] > 9) {
            uint8_t flag = *x++;
            if (flag & ANT_EXT_MESG_BITFIELD_DEVICE_ID) {
                id = (hub_ant_id_t){ (uint16_t)(x[0] | x[1] << 8), x[2], x[3] };
                x += 4;
            }
            if (flag & ANT_EXT_MESG_BITFIELD_RSSI) rssi = (int8_t)x[1];   /* measurement type, RSSI, threshold */
        }
        hub_ant_rx(&port_hub, ch, m + 3, id, rssi, now);
        return;
    }
    case EVENT_RX_FAIL_GO_TO_SEARCH:
        hub_ant_search(&port_hub, ch, now);
        return;
    case EVENT_CHANNEL_CLOSED:
        ant_channel_unassign(ch);
        hub_ant_closed(&port_hub, ch, now);
        return;
    default:
        return;
    }
}
