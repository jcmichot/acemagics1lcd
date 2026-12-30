#include "panel.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Five columns per glyph, low bit at the top. */
static const unsigned char font[128][5] = {
    ['0'] = {62, 65, 65, 65, 62},  ['1'] = {0, 66, 127, 64, 0},
    ['2'] = {98, 81, 73, 73, 70},  ['3'] = {34, 65, 73, 73, 54},
    ['4'] = {24, 20, 18, 127, 16}, ['5'] = {39, 69, 69, 69, 57},
    ['6'] = {62, 73, 73, 73, 50},  ['7'] = {1, 113, 9, 5, 3},
    ['8'] = {54, 73, 73, 73, 54},  ['9'] = {38, 73, 73, 73, 62},
    [':'] = {0, 0, 36, 0, 0},      ['.'] = {0, 64, 0, 0, 0},
    ['-'] = {8, 8, 8, 8, 8},       ['%'] = {35, 19, 8, 100, 98},
    ['*'] = {6, 9, 9, 6, 0},       ['A'] = {126, 9, 9, 9, 126},
    ['B'] = {127, 73, 73, 73, 54}, ['C'] = {62, 65, 65, 65, 34},
    ['D'] = {127, 65, 65, 34, 28}, ['E'] = {127, 73, 73, 73, 65},
    ['F'] = {127, 9, 9, 9, 1},     ['L'] = {127, 64, 64, 64, 64},
    ['M'] = {127, 2, 12, 2, 127},  ['N'] = {127, 4, 8, 16, 127},
    ['O'] = {62, 65, 65, 65, 62},  ['P'] = {127, 9, 9, 9, 6},
    ['R'] = {127, 9, 25, 41, 70},  ['S'] = {38, 73, 73, 73, 50},
    ['T'] = {1, 1, 127, 1, 1},     ['U'] = {63, 64, 64, 64, 63},
    ['+'] = {8, 8, 62, 8, 8},      ['Y'] = {1, 2, 124, 2, 1},
    ['G'] = {62, 65, 73, 73, 58},  ['H'] = {127, 8, 8, 8, 127},
    ['I'] = {0, 65, 127, 65, 0},   ['K'] = {127, 8, 20, 34, 65},
    ['J'] = {32, 64, 65, 63, 1},   ['Q'] = {62, 65, 81, 33, 94},
    ['V'] = {31, 32, 64, 32, 31},  ['X'] = {99, 20, 8, 20, 99},
    ['Z'] = {97, 81, 73, 69, 67},  ['/'] = {96, 16, 8, 4, 3},
    ['W'] = {63, 64, 56, 64, 63}};
enum { WHITE = 0xf5fbff, BLUE = 0x65ceff, MINT = 0x5df4d0, DIM = 0x9ab5d4 };
static uint8_t *pixels;

/* In portrait, native (0,0) is the upper right corner. */
static int offset(int x, int y) { return 2 * ((WIDTH - 1 - x) * HEIGHT + y); }
static void dot(int x, int y, unsigned c)
{
    if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT)
        return;
    int p = offset(x, y);
    unsigned rgb = ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
    pixels[p] = rgb >> 8;
    pixels[p + 1] = rgb;
}
static void label(int cx, int y, int scale, unsigned c, const char *s)
{
    int x = cx - ((int)strlen(s) * 6 - 1) * scale / 2;
    for (; *s; s++, x += 6 * scale)
        for (int i = 0; i < 5 * scale; i++)
            for (int j = 0; j < 7 * scale; j++)
                if (font[(unsigned char)*s][i / scale] & (1 << (j / scale)))
                    dot(x + i, y + j, c);
}
static void field(int cx, int y, const char *name, int n, const char *suffix)
{
    char value[24] = "--";
    if (n >= 0)
        snprintf(value, sizeof value, "%d%s", n, suffix);
    label(cx, y, 1, DIM, name);
    label(cx, y + 15, 2, WHITE, value);
}
void render(const struct metrics *m, uint8_t *out)
{
    static uint8_t background[BYTES];
    static int ready;
    if (!ready) {
        pixels = background;
        /* Keep the power ring static for cheap incremental refreshes. */
        for (int y = 0; y < HEIGHT; y++)
            for (int x = 0; x < WIDTH; x++) {
                unsigned c = 0x081020 + (unsigned)(y / 24) * 0x10102;
                double r = hypot(x - 85, y - 145);
                if (r < 73)
                    c = 0x091426;
                if (r >= 68 && r < 72 && y < 185)
                    c = x < 85 ? BLUE : MINT;
                if (r >= 63 && r < 64 && y < 181)
                    c = 0x234261;
                if ((y == 58 || y == 241 || y == 283) && x > 11 && x < 158)
                    c = 0x254362;
                dot(x, y, c);
            }
        ready = 1;
    }
    memcpy(out, background, BYTES);
    pixels = out;
    field(43, 15, "CPU TEMP", m->temp, "*C");
    field(127, 15, "MEM LOAD", m->memory, "%");
    label(85, 106, 1, BLUE, "CPU POWER");
    char buf[32] = "--";
    if (m->watts >= 0)
        snprintf(buf, sizeof buf, "%.1f", m->watts);
    label(85, 129, 3, WHITE, buf);
    label(85, 164, 1, MINT, "WATTS");
    strftime(buf, sizeof buf, "%H:%M", &m->now);
    label(85, 191, 3, WHITE, buf);
    strftime(buf, sizeof buf, "%Y.%m.%d", &m->now);
    label(85, 224, 1, DIM, buf);
    field(43, 248, "CPU BUSY", m->cpu, "%");
    const char *titles[] = {"CPU GHZ", "NVME TEMP", "UPTIME", "NET MB/S", "ZFS HEALTH"};
    label(127, 248, 1, DIM, titles[m->mode]);
    describe(m, buf, sizeof buf);
    if (m->mode == NETWORK && m->rx >= 0 && m->tx >= 0) {
        snprintf(buf, sizeof buf, "RX %.2f", m->rx);
        label(127, 259, 1, MINT, buf);
        snprintf(buf, sizeof buf, "TX %.2f", m->tx);
        label(127, 270, 1, WHITE, buf);
    } else {
        int scale = strlen(buf) > 6 ? 1 : 2;
        label(127, scale == 1 ? 266 : 263, scale, WHITE, buf);
    }
    const char *periods[] = {"1M", "5M", "15M"};
    for (int i = 0; i < 3; i++) {
        int center = 29 + 56 * i;
        label(center, 289, 1, DIM, periods[i]);
        if (m->load[i] < 0)
            strcpy(buf, "--");
        else if (m->load[i] >= 100000)
            strcpy(buf, "99999+");
        else
            snprintf(buf, sizeof buf, "%.2f", m->load[i]);
        label(center, 301, strlen(buf) <= 4 ? 2 : 1, MINT, buf);
    }
}
int preview(const char *path, const uint8_t *frame)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    fprintf(f, "P6\n%d %d\n255\n", WIDTH, HEIGHT);
    for (int y = 0; y < HEIGHT; y++)
        for (int x = 0; x < WIDTH; x++) {
            int p = offset(x, y), c = frame[p] * 256 + frame[p + 1];
            fputc((c >> 11) * 255 / 31, f);
            fputc(((c >> 5) & 63) * 255 / 63, f);
            fputc((c & 31) * 255 / 31, f);
        }
    int failed = ferror(f);
    return fclose(f) || failed ? -1 : 0;
}
static void little(uint8_t *dst, int v)
{
    dst[0] = v;
    dst[1] = v >> 8;
}
/* Native panel coordinates. A report contains at most 2048 RGB565 pixels. */
int send_rect(const uint8_t *frame, int x, int y, int w, int h, int (*send_report)(uint8_t *))
{
    if (w < 1 || h < 1 || w > 255 || h > 255 || x < 0 || y < 0 || x > HEIGHT - w ||
        y > WIDTH - h || w * h > 2048)
        return -1;
    uint8_t b[REPORT] = {0x55, 0xa2};
    little(b + 2, x);
    little(b + 4, y);
    b[6] = w;
    b[7] = h;
    for (int j = 0; j < h; j++)
        memcpy(b + 8 + 2 * j * w, frame + 2 * ((y + j) * HEIGHT + x), 2 * w);
    return send_report(b);
}

int update(const uint8_t *frame, const uint8_t *old, int (*send_report)(uint8_t *))
{
    uint8_t b[REPORT];
    if (!old) {
        for (int i = 0; i < BYTES; i += 4096) {
            int n = BYTES - i > 4096 ? 4096 : BYTES - i;
            memset(b, 0, sizeof b);
            b[0] = 0x55;
            b[1] = 0xa3;
            b[2] = !i ? 0xf0 : i + n == BYTES ? 0xf2 : 0xf1;
            b[3] = 1 + i / 4096;
            little(b + 4, i);
            little(b + 6, n);
            memcpy(b + 8, frame + i, n);
            if (send_report(b))
                return -1;
        }
        return 0;
    }
    /* Split native rows into bands and trim unchanged edges. */
    for (int y = 0; y < WIDTH; y += 40)
        for (int x = 0; x < HEIGHT; x += 50) {
            int left = x + 50, right = x - 1, top = y + 40, bottom = y - 1;
            int width = x + 50 > HEIGHT ? HEIGHT - x : 50;
            for (int j = y; j < y + 40 && j < WIDTH; j++) {
                int row = 2 * (j * HEIGHT + x);
                if (!memcmp(frame + row, old + row, 2 * width))
                    continue;
                for (int i = x; i < x + 50 && i < HEIGHT; i++) {
                    int p = 2 * (j * HEIGHT + i);
                    if (frame[p] == old[p] && frame[p + 1] == old[p + 1])
                        continue;
                    if (i < left)
                        left = i;
                    if (i > right)
                        right = i;
                    if (j < top)
                        top = j;
                    if (j > bottom)
                        bottom = j;
                }
            }
            if (right < left)
                continue;
            if (send_rect(frame, left, top, right - left + 1, bottom - top + 1, send_report))
                return -1;
        }
    return 0;
}
