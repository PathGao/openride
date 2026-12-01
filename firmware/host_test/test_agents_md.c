#include <string.h>
#include "agents_md.h"
#include "check.h"
#include "csv.h"

static void generated_facts(void)
{
    static char b[8192];
    agents_md_info_t in = { "fw-v0.1.0", "2026-12-01T08:00:00Z", 3 };
    size_t n = agents_md_write(b, sizeof b, &in);
    CHECK(n > 0 && n == strlen(b));
    CHECK(strstr(b, "fw-v0.1.0") && strstr(b, "2026-12-01T08:00:00Z"));
    CHECK(strstr(b, "当前有 3 次骑行记录"));
    CHECK(strstr(b, "WGS-84"));
    /* the CSV column list is the one the exporter writes, not a second copy */
    char cols[256];
    size_t cl = csv_header(cols, sizeof cols);
    cols[cl - 2] = 0;
    CHECK(strstr(b, cols) != NULL);
    for (int i = 0; i <= FUS_DR_LOST; i++) CHECK(strstr(b, csv_source_name((fusion_state_t)i)) != NULL);
    CHECK(strstr(b, "| 5 | `dead_reckoning_lost` |") != NULL);
}

static void too_small(void)
{
    char b[100];
    agents_md_info_t in = { "fw", "t", 0 };
    CHECK_EQ(agents_md_write(b, sizeof b, &in), 0);
}

int main(void)
{
    RUN(generated_facts);
    RUN(too_small);
    return DONE();
}
