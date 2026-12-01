/* Glue between the radio stacks' threads and the hub thread (docs/SENSOR-HUB.md §4.2). Stack callbacks only copy
 * their event into the hub queue with port_post; the hub thread hands it to ant_port_event / ble_port_event, which
 * call into hub.c. So hub.c is only ever entered from one thread. */
#ifndef OPENRIDE_HUB_PORT_H
#define OPENRIDE_HUB_PORT_H
#include <stdbool.h>
#include <stdint.h>
#include "hub.h"

enum { EV_UART, EV_TICK, EV_ANT, EV_BLE_ADV, EV_BLE_UP, EV_BLE_DOWN, EV_BLE_DATA };

#define PORT_ANT_MSG 44              /* >= MESG_BUFFER_SIZE of ant_parameters.h, checked in ant_port.c */
#define PORT_BLE_DATA 40

typedef struct {
    uint8_t kind;
    union {
        struct { uint8_t ch, event; uint8_t msg[PORT_ANT_MSG]; } ant;
        struct { uint8_t addr[6]; bool random; int8_t rssi; uint8_t type; char name[30]; } adv;
        struct { uint8_t addr[6]; bool ok; } up;
        struct { uint8_t addr[6]; uint8_t n; uint8_t d[PORT_BLE_DATA]; } data;
    } u;
} port_ev_t;

/* Any thread or ISR. false when the queue is full (counted, reported as FAULT_OVERFLOW). */
bool port_post(const port_ev_t *e);

extern hub_t port_hub;
uint32_t port_now(void);

bool ant_port_init(void);
void ant_port_event(const port_ev_t *e);
bool ant_port_key(void *ctx, const uint8_t key[8]);
bool ant_port_open(void *ctx, uint8_t ch, const hub_ant_cfg_t *c);
void ant_port_close(void *ctx, uint8_t ch);

bool ble_port_init(void);
void ble_port_event(const port_ev_t *e);
bool ble_port_scan(void *ctx, bool on);
bool ble_port_connect(void *ctx, const uint8_t addr[6], bool random, openride_link_SensorType type);
void ble_port_disconnect(void *ctx, const uint8_t addr[6]);

#endif
