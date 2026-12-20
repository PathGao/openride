#include <string.h>
#include "../../host_test/check.h"
#include "main/light_check.h"

static struct {
    int calls, fail_at, probes, channels;
    bool stuck;
    uint8_t tca[8], staged[0x4a], active[0x4a];
} mock;

static void setup(int fail_at)
{
    memset(&mock, 0, sizeof mock);
    mock.fail_at = fail_at;
    /* Warm restart: stale outputs must be cleared before enabling via SSD. */
    memset(mock.staged, 0xff, sizeof mock.staged);
    memset(mock.active, 0xff, sizeof mock.active);
    mock.tca[3] = 0xa5;
    mock.tca[7] = 0x5b;
}

static bool ok(void)
{
    ++mock.calls;
    return mock.calls != mock.fail_at && !(mock.stuck && mock.calls > mock.fail_at);
}

static bool powered(void) { return mock.tca[3] & ~mock.tca[7] & 1; }

static bool probe(uint8_t addr)
{
    CHECK_EQ(addr, mock.probes ? 0x3c : 0x20);
    ++mock.probes;
    return ok() && (addr == 0x20 || powered());
}

static bool read_reg(uint8_t reg, uint8_t *v)
{
    if (!ok()) return false;
    CHECK(reg == 3 || reg == 7);
    *v = mock.tca[reg];
    return true;
}

static bool write_reg(uint8_t addr, uint8_t reg, uint8_t value)
{
    if (!ok()) return false;
    if (addr == 0x20) {
        CHECK(reg == 3 || reg == 7);
        CHECK_EQ((value ^ mock.tca[reg]) & 0xfe, 0);
        mock.tca[reg] = value;
        return true;
    }
    CHECK_EQ(addr, 0x3c);
    if (!powered()) return false;
    switch (reg) {
    case 0: mock.active[0] = value; break;
    case 0x4f:
        CHECK_EQ(value, 0);
        memset(mock.staged, 0, sizeof mock.staged);
        memset(mock.active, 0, sizeof mock.active);
        break;
    case 0x25:
        CHECK_EQ(value, 0);
        memcpy(mock.active + 1, mock.staged + 1, sizeof mock.staged - 1);
        break;
    default:
        CHECK(reg < 0x4a);
        if (reg >= 0x4a) return false;
        mock.staged[reg] = value;
    }
    return true;
}

static void delay_ms(unsigned ms)
{
    if (ms == 10) return;
    CHECK_EQ(ms, 300);
    CHECK(powered());
    CHECK_EQ(mock.active[0], 1);
    for (int i = 0; i < 36; ++i) {
        CHECK_EQ(mock.active[0x26 + i], i == mock.channels ? 7 : 0);
        if (i == mock.channels) CHECK_EQ(mock.active[1 + i], 8);
    }
    ++mock.channels;
}

int main(void)
{
    const check_io_t io = {probe, read_reg, write_reg, delay_ms};
    setup(0);
    CHECK_EQ(light_check(&io, false), PROBE_ONLY);
    CHECK_EQ(mock.calls, 2);
    CHECK_EQ(mock.probes, 2);

    setup(0);
    CHECK_EQ(light_check(&io, true), TEST_OK);
    CHECK_EQ(mock.channels, 36);
    CHECK_EQ(mock.active[0], 0);
    CHECK(!powered());
    int calls = mock.calls;
    for (int i = 1; i <= calls; ++i) {
        setup(i);
        CHECK_EQ(light_check(&io, true), TEST_FAILED);
        CHECK(!powered());
    }
    setup(calls - 2);
    mock.stuck = true;
    CHECK_EQ(light_check(&io, true), SHUTDOWN_FAILED);
    return DONE();
}
