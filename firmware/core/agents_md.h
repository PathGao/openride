/* /AGENTS.md on the data disk: fixed template + current facts (FIRMWARE §9, §9.1). */
#ifndef OPENRIDE_AGENTS_MD_H
#define OPENRIDE_AGENTS_MD_H
#include <stddef.h>

typedef struct {
    const char *fw_version;     /* "fw-v0.1.0" */
    const char *generated_utc;  /* "2026-12-01T08:00:00Z" */
    unsigned    activities;     /* number of rides in /activities/ */
} agents_md_info_t;

/* Returns the length written, or 0 if cap is too small. */
size_t agents_md_write(char *buf, size_t cap, const agents_md_info_t *info);

#endif
