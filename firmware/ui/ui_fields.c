#include "ui_fields.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "cJSON.h"

const ui_field_info_t ui_fields[UI_F_COUNT] = {
#define F(id, key, name, unit, fmt) { key, name, unit, UI_FMT_##fmt },
#include "fields.def"
#undef F
};

int ui_field_by_key(const char *key)
{
    for (int i = 0; i < UI_F_COUNT; i++)
        if (strcmp(ui_fields[i].key, key) == 0) return i;
    return -1;
}

static void dur(char *b, size_t n, long s)
{
    if (s >= 3600) snprintf(b, n, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
    else snprintf(b, n, "%ld:%02ld", s / 60, s % 60);
}

void ui_field_format(ui_field_t f, float v, char *b, size_t n, const char **unit)
{
    if (isnan(v)) { snprintf(b, n, "--"); return; }
    switch (ui_fields[f].fmt) {
    case UI_FMT_D0: snprintf(b, n, "%.0f", v); break;
    case UI_FMT_D1: snprintf(b, n, "%.1f", v); break;
    case UI_FMT_D2: snprintf(b, n, "%.2f", v); break;
    case UI_FMT_DIST: snprintf(b, n, v < 100 ? "%.2f" : "%.1f", v); break;   /* km */
    case UI_FMT_CLOCK: { long m = (long)v; snprintf(b, n, "%ld:%02ld", m / 60 % 24, m % 60); break; }
    case UI_FMT_DUR: dur(b, n, (long)v); break;
    case UI_FMT_ZONE: snprintf(b, n, "Z%.0f", v); break;
    case UI_FMT_BAL: snprintf(b, n, "%.0f/%.0f", v, 100 - v); break;            /* left share in % */
    case UI_FMT_TURN:                                                            /* metres */
        if (v < 1000) snprintf(b, n, "%.0f", v);
        else { snprintf(b, n, "%.1f", v / 1000); if (unit) *unit = "km"; }
        break;
    }
}

bool ui_cells_valid(int n) { return (n >= 1 && n <= 6) || n == 8 || n == 10; }

void ui_layout_default(ui_layout_t *o)
{
    static const uint8_t p1[] = { UI_F_SPEED, UI_F_DISTANCE, UI_F_TIMER_TIME, UI_F_HR };
    static const uint8_t p2[] = { UI_F_SPEED, UI_F_CADENCE, UI_F_POWER_3S, UI_F_HR, UI_F_GRADE, UI_F_ASCENT, UI_F_AVG_SPEED, UI_F_LR_BALANCE };
    static const uint8_t p3[] = { UI_F_CLOCK, UI_F_ELAPSED_TIME, UI_F_ALTITUDE, UI_F_TEMPERATURE, UI_F_AVG_HR, UI_F_AVG_POWER };
    memset(o, 0, sizeof *o);
    o->n_pages = 3;
    o->page[0].n = sizeof p1; memcpy(o->page[0].field, p1, sizeof p1);
    o->page[1].n = sizeof p2; memcpy(o->page[1].field, p2, sizeof p2);
    o->page[2].n = sizeof p3; memcpy(o->page[2].field, p3, sizeof p3);
}

static int line_at(const char *json, const char *p)
{
    int line = 1;
    for (const char *c = json; *c && c < p; c++) line += *c == '\n';
    return line;
}

/* cJSON keeps no positions: the line of a bad value is where its quoted text first appears. */
static int line_of(const char *json, const char *s)
{
    char q[UI_PLUGIN_REF_MAX + 3];
    snprintf(q, sizeof q, "\"%s\"", s);
    const char *p = strstr(json, q);
    return p ? line_at(json, p) : 0;
}

ui_layout_err_t ui_layout_parse(const char *json, ui_layout_t *out, int *line)
{
    ui_layout_t l;
    memset(&l, 0, sizeof l);
    ui_layout_err_t e = UI_LAYOUT_OK;
    *line = 0;
    const char *end = NULL;
    cJSON *root = cJSON_ParseWithOpts(json, &end, 0);
    if (!root) { *line = end ? line_at(json, end) : 0; ui_layout_default(out); return UI_LAYOUT_SYNTAX; }
    cJSON *ver = cJSON_GetObjectItemCaseSensitive(root, "version");
    cJSON *pages = cJSON_GetObjectItemCaseSensitive(root, "pages");
    if (!cJSON_IsNumber(ver) || ver->valueint != 1 || !cJSON_IsArray(pages)) { e = UI_LAYOUT_VERSION; goto done; }
    cJSON *pg;
    cJSON_ArrayForEach(pg, pages) {
        if (l.n_pages == UI_LAYOUT_PAGES) { e = UI_LAYOUT_TOO_MANY; goto done; }
        cJSON *cells = cJSON_GetObjectItemCaseSensitive(pg, "cells"), *fields = cJSON_GetObjectItemCaseSensitive(pg, "fields");
        if (!cJSON_IsNumber(cells) || !ui_cells_valid(cells->valueint) || !cJSON_IsArray(fields)
            || cJSON_GetArraySize(fields) != cells->valueint) { e = UI_LAYOUT_CELL_COUNT; goto done; }
        int i = 0;
        cJSON *f;
        cJSON_ArrayForEach(f, fields) {
            const char *k = cJSON_GetStringValue(f);
            int id = k ? ui_field_by_key(k) : -1;
            if (id < 0 && k && strncmp(k, "plugin:", 7) == 0 && strlen(k) < UI_PLUGIN_REF_MAX) {
                int s = 0;
                while (s < l.n_plugins && strcmp(l.plugin_ref[s], k) != 0) s++;
                if (s == UI_MAX_PLUGIN) { e = UI_LAYOUT_TOO_MANY; *line = line_of(json, k); goto done; }
                if (s == l.n_plugins) strcpy(l.plugin_ref[l.n_plugins++], k);
                id = UI_F_PLUGIN0 + s;
            }
            if (id < 0) { e = UI_LAYOUT_UNKNOWN_FIELD; *line = k ? line_of(json, k) : 0; goto done; }
            l.page[l.n_pages].field[i++] = (uint8_t)id;
        }
        l.page[l.n_pages++].n = (uint8_t)cells->valueint;
    }
    if (l.n_pages == 0) e = UI_LAYOUT_CELL_COUNT;
done:
    cJSON_Delete(root);
    if (e == UI_LAYOUT_OK) *out = l; else ui_layout_default(out);
    return e;
}
