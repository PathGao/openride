#include "light_check.h"

/* TCA9535 table 6-3, IS31FL3236A Rev. I pp. 7–9. P10 drives SDB, with R85 pulling down. */
enum { OUTPUT1 = 3, CONFIG1 = 7, SDB = 1, SSD = 0, CONTROL = 0x26, UPDATE = 0x25, RESET = 0x4f };

static bool set_bit(const check_io_t *io, uint8_t reg, bool high)
{
    uint8_t v;
    if (!io->read(reg, &v)) return false;
    return io->write(TCA9535, reg, high ? v | SDB : v & ~SDB);
}

static bool sweep(const check_io_t *io)
{
    if (!set_bit(io, OUTPUT1, true) || !set_bit(io, CONFIG1, false)) return false;
    io->delay_ms(10);
    if (!io->probe(IS31FL3236A) || !io->write(IS31FL3236A, RESET, 0)) return false;
    /* OUT1..36 follow the strip, RGB per position. UPDATE latches PWM and
       enables together. Limit each step to one die at IMAX/4 and 8/256 duty. */
    for (int i = 0; i < 36; ++i) {
        if (i && !io->write(IS31FL3236A, CONTROL + i - 1, 0)) return false;
        if (!io->write(IS31FL3236A, 1 + i, 8) ||
            !io->write(IS31FL3236A, CONTROL + i, 7) ||
            !io->write(IS31FL3236A, UPDATE, 0)) return false;
        if (!i && !io->write(IS31FL3236A, SSD, 1)) return false;
        io->delay_ms(300);
    }
    return true;
}

check_result_t light_check(const check_io_t *io, bool enable)
{
    bool found = io->probe(TCA9535);
    if (!enable) {
        io->probe(IS31FL3236A);  /* NACK is possible while SDB is low. */
        return PROBE_ONLY;
    }
    if (!found) return TEST_FAILED;
    bool ok = sweep(io);
    /* Try hardware shutdown even if the driver or the bus failed mid-animation. */
    bool soft = io->write(IS31FL3236A, SSD, 0);
    if (!set_bit(io, OUTPUT1, false)) {
        if (!set_bit(io, OUTPUT1, false)) return SHUTDOWN_FAILED;
        ok = false;
    }
    return ok && soft ? TEST_OK : TEST_FAILED;
}
