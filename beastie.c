#include "panel.h"
#include "sprites.h"
#include <string.h>

/* Each column is contiguous in the controller's landscape memory.
 * Prepare both walking directions once for the selected orientation. */
enum { TOP = 45, ROWS = 25, RADIUS = 20, COLS = 41, STRIDE = ROWS * 2 };
static uint8_t columns[2][20][COLS][STRIDE], empty[STRIDE];
static int inverted;

static void encode(uint8_t *column, int y, unsigned color)
{
    unsigned rgb = ((color >> 8) & 0xf800) | ((color >> 5) & 0x7e0) | ((color >> 3) & 31);
    int p = 2 * (inverted ? ROWS - 1 - y : y);
    column[p] = rgb >> 8;
    column[p + 1] = rgb;
}

void beastie_init(int flip)
{
    inverted = flip;
    for (int y = 0; y < ROWS; y++) {
        unsigned bg = y == ROWS - 1 ? 0x28516c : 0x081020;
        encode(empty, y, bg);
        for (int t = 0; t < 20; t++)
            for (int x = 0; x < COLS; x++) {
                unsigned char key = poses[t][y][x];
                unsigned c = !key || key == ' ' ? bg : palette[key];
                encode(columns[0][t][x], y, c);
                encode(columns[1][t][COLS - 1 - x], y, c);
            }
    }
}

/* Six two-second steps per crossing. Hold still during the downswing. */
static int center(unsigned tick)
{
    int phase = tick % 120, walk = phase % 20;
    int distance = 12 * (phase / 20) + (walk > 12 ? 12 : walk);
    int advance = (110 * distance + 36) / 72;
    return tick % 240 < 120 ? 30 + advance : 140 - advance;
}

static int native_x(void) { return inverted ? HEIGHT - TOP - ROWS : TOP; }
static int native_y(int x) { return inverted ? x : WIDTH - 1 - x; }

static void paint(uint8_t *frame, unsigned tick, int left, int right)
{
    int start = center(tick) - RADIUS;
    for (int x = left; x <= right; x++) {
        int i = x - start;
        const uint8_t *src =
            i < 0 || i >= COLS ? empty : columns[tick % 240 >= 120][tick % 20][i];
        memcpy(frame + 2 * (native_y(x) * HEIGHT + native_x()), src, STRIDE);
    }
}

/* Called after rendering metrics, including after any 180 degree flip. */
void beastie_draw(uint8_t *frame, unsigned tick) { paint(frame, tick, 9, WIDTH - 10); }

/* Cover the previous and current positions together, erasing the trail.
 * A delayed USB transfer can skip poses. Split long jumps at 2048 pixels. */
int beastie_step(uint8_t *frame, unsigned previous, unsigned tick,
                 int (*send_report)(uint8_t *))
{
    if (previous % 240 == tick % 240)
        return 0;
    int a = center(previous), b = center(tick);
    int left = (a < b ? a : b) - RADIUS;
    int right = (a > b ? a : b) + RADIUS;
    paint(frame, tick, left, right);
    int y = native_y(inverted ? left : right);
    for (int n = right - left + 1; n > 0;) {
        int rows = n > 2048 / ROWS ? 2048 / ROWS : n;
        if (send_rect(frame, native_x(), y, ROWS, rows, send_report))
            return -1;
        y += rows;
        n -= rows;
    }
    return 0;
}
