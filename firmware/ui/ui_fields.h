/* Data field table (fields.def) and the data page layout file /config/layout.json (FIRMWARE Q12). */
#ifndef OPENRIDE_UI_FIELDS_H
#define OPENRIDE_UI_FIELDS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
#define F(id, key, name, unit, fmt) UI_F_##id,
#include "fields.def"
#undef F
    UI_F_COUNT
} ui_field_t;

#define UI_MAX_PLUGIN 4
#define UI_F_PLUGIN0 UI_F_COUNT          /* layout cells >= this are plugin slots */
#define UI_PLUGIN_REF_MAX 64

typedef enum { UI_FMT_D0, UI_FMT_D1, UI_FMT_D2, UI_FMT_DIST, UI_FMT_CLOCK, UI_FMT_DUR, UI_FMT_ZONE, UI_FMT_BAL, UI_FMT_TURN } ui_fmt_t;

typedef struct { const char *key, *name, *unit; ui_fmt_t fmt; } ui_field_info_t;
extern const ui_field_info_t ui_fields[UI_F_COUNT];

/* Field by layout key, -1 if unknown. */
int ui_field_by_key(const char *key);
/* Value text, "--" for NaN. *unit may be replaced (distance to the next turn switches m / km). */
void ui_field_format(ui_field_t f, float v, char *buf, size_t n, const char **unit);

/* Layout file. Errors carry the 1-based line, for the banner "哪个文件、第几行出错" (ui.md §3.2). */
#define UI_LAYOUT_PAGES 8
#define UI_LAYOUT_CELLS 10
typedef struct {
    uint8_t n_pages;
    struct { uint8_t n, field[UI_LAYOUT_CELLS]; } page[UI_LAYOUT_PAGES];
    uint8_t n_plugins;
    char plugin_ref[UI_MAX_PLUGIN][UI_PLUGIN_REF_MAX];   /* "plugin:<source_id>/<key>" */
} ui_layout_t;

typedef enum { UI_LAYOUT_OK, UI_LAYOUT_SYNTAX, UI_LAYOUT_VERSION, UI_LAYOUT_CELL_COUNT, UI_LAYOUT_UNKNOWN_FIELD,
               UI_LAYOUT_TOO_MANY } ui_layout_err_t;
/* On error *out holds the built-in default and *line the offending line (0 if not known). */
ui_layout_err_t ui_layout_parse(const char *json, ui_layout_t *out, int *line);
void ui_layout_default(ui_layout_t *out);
bool ui_cells_valid(int n);

#endif
