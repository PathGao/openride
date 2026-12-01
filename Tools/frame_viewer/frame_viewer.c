/* Screen of the dev board without a panel (FIRMWARE §5.6). Stream format: firmware/core/mirror.h.
 *   frame_viewer COM5 [--nmea DIR/nmea.txt] [--zoom N]   live: shows the board's screen, keyboard = the 5 keys,
 *                                                       optionally replays a RECORDING.md nmea.txt as the GNSS
 *   frame_viewer --check STREAM EXPECTED                  decode a recorded stream and compare the final screen
 *                                                       with EXPECTED (240x320 RGB565 little-endian); exit 0 = same
 * Keys: Esc/Q = K1, Up/W = K2, Down/S = K3, Enter/Space = K4 (as the simulator). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mirror.h"
#ifdef FV_SDL
#define SDL_MAIN_HANDLED
#include <SDL.h>
#endif

#define SCR_W 240
#define SCR_H 320

static uint16_t fb[SCR_W * SCR_H];
static uint32_t frames, rects, bad_rects;
static bool dirty;

static void on_rect(void *ctx, const mirror_rect_t *r, const uint8_t *px)
{
    rects++;
    if (r->x + r->w > SCR_W || r->y + r->h > SCR_H) { bad_rects++; return; }
    for (int row = 0; row < r->h; row++)
        memcpy(&fb[(r->y + row) * SCR_W + r->x], px + (size_t)row * r->w * 2, (size_t)r->w * 2);
    if (r->flags & MIRROR_LAST) { frames++; dirty = true; }
}

static uint8_t *read_file(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "cannot open %s\n", path); return NULL; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    rewind(f);
    uint8_t *b = malloc(len > 0 ? (size_t)len : 1);
    *n = fread(b, 1, (size_t)len, f);
    fclose(f);
    return b;
}

static int check(const char *stream, const char *expected)
{
    static uint8_t buf[SCR_W * SCR_H * 2];
    size_t n, ne;
    uint8_t *s = read_file(stream, &n), *e = read_file(expected, &ne);
    if (!s || !e) return 2;
    mirror_rx_t rx;
    mirror_rx_init(&rx, buf, sizeof buf);
    for (size_t i = 0; i < n; i += 1000) mirror_rx_feed(&rx, s + i, n - i < 1000 ? n - i : 1000, on_rect, NULL);
    int diff = ne == sizeof fb ? 0 : -1;
    for (size_t i = 0; diff >= 0 && i < SCR_W * SCR_H; i++) diff += fb[i] != ((const uint16_t *)e)[i];
    bool same = diff == 0;
    printf("%u frames, %u rectangles (%u out of screen), %u bytes skipped: %s (%d pixels differ)\n", frames, rects,
           bad_rects, rx.dropped, same ? "same as expected" : "DIFFERENT", diff);   /* -1: EXPECTED is not one screen */
    return same && frames > 0 && !bad_rects && !rx.dropped ? 0 : 1;
}

#ifdef FV_SDL
/* ---- serial port ---- */
#ifdef _WIN32
#include <windows.h>
static HANDLE port = INVALID_HANDLE_VALUE;
static bool port_open(const char *name)
{
    char path[64];
    snprintf(path, sizeof path, "\\\\.\\%s", name);
    port = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (port == INVALID_HANDLE_VALUE) return false;
    COMMTIMEOUTS t = { MAXDWORD, 0, 0, 0, 500 };   /* reads return at once with what is there */
    SetCommTimeouts(port, &t);
    EscapeCommFunction(port, SETDTR);              /* the board only sends while DTR is set */
    return true;
}
static long port_read(uint8_t *b, size_t n) { DWORD got = 0; return ReadFile(port, b, (DWORD)n, &got, NULL) ? (long)got : -1; }
static void port_write(const uint8_t *b, size_t n) { DWORD put; WriteFile(port, b, (DWORD)n, &put, NULL); }
#else
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>
static int port = -1;
static bool port_open(const char *name)
{
    if ((port = open(name, O_RDWR | O_NOCTTY | O_NONBLOCK)) < 0) return false;
    struct termios t;
    tcgetattr(port, &t);
    cfmakeraw(&t);
    tcsetattr(port, TCSANOW, &t);
    return true;
}
static long port_read(uint8_t *b, size_t n) { long r = read(port, b, n); return r < 0 ? 0 : r; }
static void port_write(const uint8_t *b, size_t n) { if (write(port, b, n) < 0) perror("write"); }
#endif

/* ---- NMEA replay: RECORDING.md nmea.txt, "t_ns<TAB>sentence" per line, sent at the recorded pace ---- */
static FILE *nmea;
static long long nmea_t0 = -1;
static uint32_t nmea_start;
static char nmea_line[300];
static bool nmea_pending;

static void nmea_pump(void)
{
    while (nmea) {
        if (!nmea_pending) {
            if (!fgets(nmea_line, sizeof nmea_line, nmea)) { fclose(nmea); nmea = NULL; puts("nmea replay finished"); return; }
            nmea_pending = true;
        }
        char *tab = strchr(nmea_line, '\t');
        if (!tab) { nmea_pending = false; continue; }
        long long t = atoll(nmea_line);
        if (nmea_t0 < 0) { nmea_t0 = t; nmea_start = SDL_GetTicks(); }
        if ((t - nmea_t0) / 1000000 > (long long)(SDL_GetTicks() - nmea_start)) return;
        char *s = tab + 1;
        s[strcspn(s, "\r\n")] = 0;
        char sentence[260];
        int len = snprintf(sentence, sizeof sentence, "%s\r\n", s);
        uint8_t pk[260];
        if (len > 0 && len < 256) port_write(pk, mirror_in_encode(pk, MIRROR_IN_NMEA, sentence, (uint8_t)len));
        nmea_pending = false;
    }
}

static int key_of(SDL_Keycode k)
{
    switch (k) {
    case SDLK_ESCAPE: case SDLK_q: return 0;
    case SDLK_UP: case SDLK_w: return 1;
    case SDLK_DOWN: case SDLK_s: return 2;
    case SDLK_RETURN: case SDLK_SPACE: return 3;
    case SDLK_LEFT: case SDLK_x: return 4;
    default: return -1;
    }
}

static int live(const char *name, const char *nmea_path, int zoom)
{
    if (!port_open(name)) { fprintf(stderr, "cannot open %s\n", name); return 2; }
    if (nmea_path && !(nmea = fopen(nmea_path, "r"))) { fprintf(stderr, "cannot open %s\n", nmea_path); return 2; }
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "%s\n", SDL_GetError()); return 2; }
    SDL_Window *win = SDL_CreateWindow("openride frame viewer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, SCR_W * zoom, SCR_H * zoom, 0);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, 0);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, SCR_W, SCR_H);
    static uint8_t buf[SCR_W * SCR_H * 2], in[16384];
    mirror_rx_t rx;
    mirror_rx_init(&rx, buf, sizeof buf);
    dirty = true;
    for (bool quit = false; !quit;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) quit = true;
            else if ((e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) && !e.key.repeat) {
                int k = key_of(e.key.keysym.sym);
                uint8_t p[2] = { (uint8_t)k, e.type == SDL_KEYDOWN }, pk[4];
                if (k >= 0) port_write(pk, mirror_in_encode(pk, MIRROR_IN_KEY, p, 2));
            }
        }
        long n = port_read(in, sizeof in);
        if (n < 0) { fprintf(stderr, "port closed\n"); break; }
        mirror_rx_feed(&rx, in, (size_t)n, on_rect, NULL);
        nmea_pump();
        if (dirty) {
            SDL_UpdateTexture(tex, NULL, fb, SCR_W * 2);
            SDL_RenderCopy(ren, tex, NULL, NULL);
            SDL_RenderPresent(ren);
            dirty = false;
        }
        if (n == 0) SDL_Delay(5);
    }
    SDL_Quit();
    return 0;
}
#endif

int main(int argc, char **argv)
{
    if (argc == 4 && !strcmp(argv[1], "--check")) return check(argv[2], argv[3]);
#ifdef FV_SDL
    const char *nmea_path = NULL;
    int zoom = 2;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--nmea") && i + 1 < argc) nmea_path = argv[++i];
        else if (!strcmp(argv[i], "--zoom") && i + 1 < argc) zoom = atoi(argv[++i]);
    }
    if (argc >= 2 && argv[1][0] != '-') return live(argv[1], nmea_path, zoom > 0 ? zoom : 2);
#endif
    fprintf(stderr, "usage: see the comment at the top of Tools/frame_viewer/frame_viewer.c\n");
    return 2;
}
