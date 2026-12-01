#include "brake.h"

void brake_init(brake_t *b) { *b = (brake_t){ 0 }; }

brake_edge_t brake_feed(brake_t *b, float a_long, float speed, uint32_t now)
{
    float d = -a_long;
    if (!b->init) { b->init = true; b->decel = d; b->last_ms = now; }
    float dt = (float)(now - b->last_ms);
    b->last_ms = now;
    b->decel += (d - b->decel) * (dt / (80.0f + dt));          /* 80 ms low-pass: road buzz out, a stop stays */
    bool past = b->active ? b->decel > BRAKE_OFF_MS2 && speed >= 1.0f : b->decel >= BRAKE_ON_MS2 && speed >= BRAKE_MIN_MPS;
    if (past != b->past) { b->past = past; b->since_ms = now; }
    if (b->active && b->decel > b->peak) b->peak = b->decel;
    if (!b->active && past && now - b->since_ms >= BRAKE_ON_MS) { b->active = true; b->peak = b->decel; return BRAKE_START; }
    if (b->active && !past && (now - b->since_ms >= BRAKE_OFF_MS || speed < 1.0f)) { b->active = false; b->past = false; return BRAKE_END; }
    return BRAKE_NONE;
}

uint32_t brake_level(const brake_t *b) { return (uint32_t)(b->peak * 10 + 0.5f); }
