#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { TCA9535 = 0x20, IS31FL3236A = 0x3c };

typedef struct {
    bool (*probe)(uint8_t addr);
    bool (*read)(uint8_t reg, uint8_t *value);  /* TCA9535 only */
    bool (*write)(uint8_t addr, uint8_t reg, uint8_t value);
    void (*delay_ms)(unsigned ms);
} check_io_t;

typedef enum { PROBE_ONLY, TEST_OK, TEST_FAILED, SHUTDOWN_FAILED } check_result_t;
check_result_t light_check(const check_io_t *io, bool enable);
