/* Style file parser and its binding to a map file's tag tables (MAPFORMAT §5). */
#include "map_vec.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { map_style_t *st; int line; char *err; size_t err_len; } ps_t;

/* Splits *s at the next sep (or at blanks when sep is 0); NULL when nothing is left. */
static char *next_tok(char **s, char sep)
{
    char *p = *s;
    if (!sep) p += strspn(p, " 	");
    if (!*p) return NULL;
    char *e = sep ? strchr(p, sep) : p + strcspn(p, " 	");
    if (e && *e) { *e = 0; *s = e + 1; } else *s = p + strlen(p);
    return p;
}

static int fail(ps_t *p, const char *msg, const char *tok)
{
    if (p->err && p->err_len) snprintf(p->err, p->err_len, "第 %d 行：%s%s%.64s", p->line, msg, tok ? "：" : "", tok ? tok : "");
    return p->line;
}

static int pool_add(map_style_t *st, const char *s, size_t n)
{
    if (st->pool_len + n + 1 > MAP_STYLE_POOL) return -1;
    int at = st->pool_len;
    memcpy(st->pool + at, s, n);
    st->pool[at + n] = 0;
    st->pool_len = (uint16_t)(st->pool_len + n + 1);
    return at;
}

static int hexcol(const char *s, uint16_t *out)
{
    if (s[0] != '#' || strlen(s) != 7) return -1;
    for (int i = 1; i < 7; i++) if (!isxdigit((unsigned char)s[i])) return -1;
    unsigned long v = strtoul(s + 1, NULL, 16);
    *out = (uint16_t)(((v >> 19) & 31) << 11 | ((v >> 10) & 63) << 5 | ((v >> 3) & 31));
    return 0;
}

/* Palette index for a key or a literal #RRGGBB (added as a nameless entry). */
static int color_ref(ps_t *p, const char *s, uint8_t *out)
{
    map_style_t *st = p->st;
    uint16_t c;
    if (s[0] == '#') {
        if (hexcol(s, &c)) return fail(p, "颜色要写成 #RRGGBB", s);
        if (st->n_colors >= MAP_STYLE_COLORS) return fail(p, "颜色太多", NULL);
        st->color_key[st->n_colors][0] = 0;
        st->day[st->n_colors] = st->night[st->n_colors] = c;
        *out = st->n_colors++;
        return 0;
    }
    for (int i = 0; i < st->n_colors; i++)
        if (!strcmp(st->color_key[i], s)) { *out = (uint8_t)i; return 0; }
    return fail(p, "没有定义的颜色名", s);
}

static int parse_match(ps_t *p, map_rule_t *r, char *m)
{
    map_style_t *st = p->st;
    if (!strcmp(m, "-")) return 0;
    char *mp = m;
    for (char *cond; (cond = next_tok(&mp, ','));) {
        if (r->n_cond >= MAP_STYLE_CONDS) return fail(p, "条件太多（最多 4 个）", NULL);
        map_cond_t *c = &r->cond[r->n_cond++];
        c->neg = *cond == '!';
        if (c->neg) cond++;
        c->first = st->n_alt;
        int key = -1;
        for (char *a; (a = next_tok(&cond, '|'));) {
            char *eq = strchr(a, '=');
            const char *v = a;
            if (eq) {
                *eq = 0;
                if (!*a) return fail(p, "条件缺标签名", NULL);
                key = pool_add(st, a, strlen(a));
                if (key < 0) return fail(p, "样式文件太大", NULL);
                v = eq + 1;
            }
            if (key < 0) return fail(p, "条件要写成 标签=值", a);
            if (!*v) return fail(p, "条件缺值", NULL);
            if (st->n_alt >= MAP_STYLE_ALTS) return fail(p, "条件太多", NULL);
            int val = pool_add(st, v, strlen(v));
            if (val < 0) return fail(p, "样式文件太大", NULL);
            st->alt[st->n_alt++] = (map_alt_t){ (uint16_t)key, (uint16_t)val };
        }
        c->n = (uint16_t)(st->n_alt - c->first);
        if (!c->n) return fail(p, "空条件", NULL);
    }
    return 0;
}

static int num(ps_t *p, const char *s, float lo, float hi, float *out)
{
    char *end;
    float v = strtof(s, &end);
    if (end == s || *end || !(v >= lo && v <= hi)) return fail(p, "数值不对", s);   /* !(..) also rejects nan */
    *out = v;
    return 0;
}

static int parse_attr(ps_t *p, map_rule_t *r, char *k, char *v)
{
    float f;
    int e;
    if (!strcmp(k, "zoom")) {
        char *dash = strchr(v, '-');
        r->zmin = 0; r->zmax = 30;
        if (!dash) { if ((e = num(p, v, 0, 30, &f))) return e; r->zmin = r->zmax = (uint8_t)f; return 0; }
        *dash = 0;
        if (*v) { if ((e = num(p, v, 0, 30, &f))) return e; r->zmin = (uint8_t)f; }
        if (dash[1]) { if ((e = num(p, dash + 1, 0, 30, &f))) return e; r->zmax = (uint8_t)f; }
        return r->zmin > r->zmax ? fail(p, "zoom 下限大于上限", NULL) : 0;
    }
    if (!strcmp(k, "e")) {
        if (!strcmp(v, "poi")) r->elem = 1; else if (!strcmp(v, "way")) r->elem = 2; else if (!strcmp(v, "any")) r->elem = 0;
        else return fail(p, "e 只能是 poi、way、any", v);
        return 0;
    }
    if (!strcmp(k, "closed")) {
        if (!strcmp(v, "yes")) r->closed = 1; else if (!strcmp(v, "no")) r->closed = 2; else return fail(p, "closed 只能是 yes、no", v);
        return 0;
    }
    if (!strcmp(k, "color") || !strcmp(k, "fill")) return color_ref(p, v, &r->color);
    if (!strcmp(k, "halo")) return color_ref(p, v, &r->halo);
    if (!strcmp(k, "dot")) return color_ref(p, v, &r->dot);
    if (!strcmp(k, "r")) { if ((e = num(p, v, 1, 20, &f))) return e; r->dot_r = (uint8_t)f; return 0; }
    if (!strcmp(k, "priority")) { if ((e = num(p, v, 0, 100, &f))) return e; r->priority = (uint8_t)f; return 0; }
    if (!strcmp(k, "spacing")) { if ((e = num(p, v, 0, 2000, &f))) return e; r->spacing = (uint16_t)f; return 0; }
    if (!strcmp(k, "text")) {
        static const char *names[] = { "name", "ref", "name+ref", "house" };
        for (int i = 0; i < 4; i++) if (!strcmp(v, names[i])) { r->text = (uint8_t)i; return 0; }
        return fail(p, "text 只能是 name、ref、name+ref、house", v);
    }
    if (!strcmp(k, "width")) {
        r->n_width = 0;
        for (char *s; (s = next_tok(&v, ','));) {
            if (r->n_width >= MAP_STYLE_STOPS) return fail(p, "width 最多 4 档", NULL);
            char *c = strchr(s, ':');
            float z = 0, w;
            if (c) { *c = 0; if ((e = num(p, s, 0, 30, &z))) return e; s = c + 1; }
            if ((e = num(p, s, 0, 64, &w))) return e;
            if (r->n_width && z <= r->wz[r->n_width - 1]) return fail(p, "width 的缩放级要递增", NULL);
            r->wz[r->n_width] = z; r->wv[r->n_width] = w; r->n_width++;
        }
        return 0;
    }
    if (!strcmp(k, "dash")) {
        r->n_dash = 0;
        for (char *s; (s = next_tok(&v, ','));) {
            if (r->n_dash >= 4) return fail(p, "dash 最多 4 个数", NULL);
            if ((e = num(p, s, 1, 100, &f))) return e;
            r->dash[r->n_dash++] = (uint8_t)f;
        }
        return r->n_dash % 2 ? fail(p, "dash 要成对", NULL) : 0;
    }
    return 0;   /* unknown attributes are ignored so new ones do not need a version bump */
}

static int parse_line(ps_t *p, char *s, bool *have_version)
{
    map_style_t *st = p->st;
    char *tok[24];
    int n = 0;
    for (char *t; (t = next_tok(&s, 0));) {
        if (n == 24) return fail(p, "一行最多 24 项", NULL);
        tok[n++] = t;
    }
    if (!n) return 0;
    if (!*have_version) {
        if (strcmp(tok[0], "openride-style") || n < 2) return fail(p, "第一行要写 openride-style 1", NULL);
        if (atoi(tok[1]) != MAP_STYLE_VERSION) return fail(p, "样式版本不支持", tok[1]);
        *have_version = true;
        return 0;
    }
    if (!strcmp(tok[0], "name")) {
        st->name[0] = 0;
        for (int i = 1; i < n; i++) {
            if (i > 1) strncat(st->name, " ", sizeof st->name - strlen(st->name) - 1);
            strncat(st->name, tok[i], sizeof st->name - strlen(st->name) - 1);
        }
        return 0;
    }
    if (!strcmp(tok[0], "color")) {
        if (n < 3) return fail(p, "color 要写 名字 白天色 [夜间色]", NULL);
        if (strlen(tok[1]) >= sizeof st->color_key[0]) return fail(p, "颜色名太长", tok[1]);
        if (st->n_colors >= MAP_STYLE_COLORS) return fail(p, "颜色太多", NULL);
        for (int i = 0; i < st->n_colors; i++) if (!strcmp(st->color_key[i], tok[1])) return fail(p, "颜色名重复", tok[1]);
        uint16_t d, nt;
        if (hexcol(tok[2], &d)) return fail(p, "颜色要写成 #RRGGBB", tok[2]);
        nt = d;
        if (n > 3 && hexcol(tok[3], &nt)) return fail(p, "颜色要写成 #RRGGBB", tok[3]);
        strcpy(st->color_key[st->n_colors], tok[1]);
        st->day[st->n_colors] = d;
        st->night[st->n_colors] = nt;
        st->n_colors++;
        return 0;
    }
    static const char *kinds[] = { "area", "line", "label", "caption" };
    int kind = -1;
    for (int i = 0; i < 4; i++) if (!strcmp(tok[0], kinds[i])) kind = i;
    if (kind < 0) return fail(p, "不认识的行", tok[0]);
    if (n < 2) return fail(p, "缺匹配条件", NULL);
    if (st->n_rules >= MAP_STYLE_RULES) return fail(p, "规则太多", NULL);
    map_rule_t *r = &st->rule[st->n_rules];
    memset(r, 0, sizeof *r);
    r->kind = (uint8_t)kind;
    r->elem = kind == MAP_R_CAPTION ? 0 : 2;
    r->closed = kind == MAP_R_AREA ? 1 : 0;
    r->zmax = 30;
    r->color = r->halo = r->dot = 0xFF;
    r->priority = 50;
    r->spacing = 200;
    r->dot_r = 3;
    r->line = (uint16_t)p->line;
    int e = parse_match(p, r, tok[1]);
    if (e) return e;
    for (int i = 2; i < n; i++) {
        char *eq = strchr(tok[i], '=');
        if (!eq) return fail(p, "属性要写成 名=值", tok[i]);
        *eq = 0;
        if ((e = parse_attr(p, r, tok[i], eq + 1))) return e;
    }
    if (r->color == 0xFF && r->kind != MAP_R_CAPTION) return fail(p, "缺 color", NULL);
    if (r->kind == MAP_R_CAPTION && r->color == 0xFF && r->dot == 0xFF) return fail(p, "caption 要有 color 或 dot", NULL);
    if (r->kind == MAP_R_LINE && !r->n_width) { r->n_width = 1; r->wv[0] = 1; }
    st->n_rules++;
    return 0;
}

int map_style_parse(map_style_t *st, const char *text, size_t len, char *err, size_t err_len)
{
    memset(st, 0, sizeof *st);
    ps_t p = { st, 0, err, err_len };
    if (err && err_len) err[0] = 0;
    bool have_version = false;
    char line[512];
    size_t i = len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3) ? 3 : 0;   /* UTF-8 byte order mark from PC editors */
    while (i < len) {
        size_t j = i;
        while (j < len && text[j] != '\n') j++;
        p.line++;
        size_t n = j - i;
        if (n >= sizeof line) return fail(&p, "这一行太长", NULL);
        memcpy(line, text + i, n);
        line[n] = 0;
        i = j + 1;
        if (line[strspn(line, " \t")] == '#') continue;   /* comment line */
        char *cr = strchr(line, '\r');
        if (cr) *cr = 0;
        int e = parse_line(&p, line, &have_version);
        if (e) return e;
    }
    if (!have_version) { p.line = 1; return fail(&p, "第一行要写 openride-style 1", NULL); }
    st->bg = st->sea = 0xFF;
    for (int k = 0; k < st->n_colors; k++) {
        if (!strcmp(st->color_key[k], "bg")) st->bg = (uint8_t)k;
        if (!strcmp(st->color_key[k], "sea")) st->sea = (uint8_t)k;
    }
    if (st->bg == 0xFF) { p.line = 1; return fail(&p, "缺 color bg", NULL); }
    if (st->sea == 0xFF) st->sea = st->bg;
    return 0;
}

void map_style_default(map_style_t *st)
{
    map_style_parse(st, map_style_default_text, strlen(map_style_default_text), NULL, 0);
}

/* ---- binding ---------------------------------------------------------------------------------------- */

static uint16_t count_conds(const map_style_t *st)
{
    uint16_t n = 0;
    for (int i = 0; i < st->n_rules; i++) n = (uint16_t)(n + st->rule[i].n_cond);
    return n;
}

size_t map_bind_mem(const map_file_t *f, const map_style_t *st)
{
    size_t cb = (count_conds(st) + 7u) / 8u;
    return cb * ((size_t)f->n_poi_tags + f->n_way_tags) + 8;
}

static bool alt_hit(const map_style_t *st, const map_alt_t *a, const char *tag)
{
    const char *k = st->pool + a->key, *v = st->pool + a->val;
    size_t kl = strlen(k);
    if (strncmp(tag, k, kl) || tag[kl] != '=') return false;
    return !strcmp(v, "*") || !strcmp(tag + kl + 1, v);
}

static void fill_bits(const map_style_t *st, const char **tags, uint16_t n, uint8_t *bits, uint16_t cb)
{
    memset(bits, 0, (size_t)n * cb);
    for (uint16_t t = 0; t < n; t++) {
        uint16_t c = 0;
        for (int i = 0; i < st->n_rules; i++)
            for (int j = 0; j < st->rule[i].n_cond; j++, c++) {
                const map_cond_t *cd = &st->rule[i].cond[j];
                for (uint16_t a = 0; a < cd->n; a++)
                    if (alt_hit(st, &st->alt[cd->first + a], tags[t])) { bits[(size_t)t * cb + c / 8] |= (uint8_t)(1u << (c % 8)); break; }
            }
    }
}

int map_bind(map_bind_t *b, const map_file_t *f, const map_style_t *st, void *mem, size_t mem_len)
{
    if (mem_len < map_bind_mem(f, st)) return MAP_E_NOMEM;
    b->f = f;
    b->st = st;
    b->n_cond = count_conds(st);
    b->cond_bytes = (uint16_t)((b->n_cond + 7u) / 8u);
    b->poi_bits = mem;
    b->way_bits = b->poi_bits + (size_t)f->n_poi_tags * b->cond_bytes;
    fill_bits(st, f->poi_tags, f->n_poi_tags, b->poi_bits, b->cond_bytes);
    fill_bits(st, f->way_tags, f->n_way_tags, b->way_bits, b->cond_bytes);
    return MAP_OK;
}
