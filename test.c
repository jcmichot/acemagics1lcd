#include "panel.h"
#include <stdio.h>
#include <string.h>

/* Emulate panel RAM independently of the encoder. */
static uint8_t ram[BYTES];
static int count;
static int receive(uint8_t *b)
{
    if (b[0] != 0x55)
        return -1;
    int x = b[2] + 256 * b[3], y = b[4] + 256 * b[5], w = b[6], h = b[7];
    if (b[1] == 0xa3) {
        int n = count == 26 ? 2304 : 4096;
        if (count >= 27 ||
            b[2] != (count == 0    ? 240
                     : count == 26 ? 242
                                   : 241) ||
            b[3] != count + 1 || y != (count * 4096 % 65536) || w + 256 * h != n)
            return -1;
        memcpy(ram + count * 4096, b + 8, n);
    } else {
        if (b[1] != 0xa2 || !w || !h || x + w > 320 || y + h > 170 || w * h > 2048)
            return -1;
        for (int j = 0; j < h; j++)
            memcpy(ram + 2 * ((y + j) * 320 + x), b + 8 + 2 * w * j, w * 2);
    }
    count++;
    return 0;
}
int selftest(void)
{
    static uint8_t a[BYTES], b[BYTES];
    struct metrics m = {.temp = 42,
                        .memory = 30,
                        .cpu = 18,
                        .watts = 4.5,
                        .now = {.tm_mday = 1},
                        .load = {0.99, 1.22, 1.18},
                        .ghz = 2.84,
                        .nvme = 48,
                        .uptime = 90000,
                        .rx = 85,
                        .tx = 12,
                        .health = "ONLINE"};
    add_temperature(&m, 3132);
    add_temperature(&m, -1);
    add_temperature(&m, 3232);
    if (m.sensors != 2 || m.temp != 45)
        return 1;
    printf("PASS temperature=45 sensors=2\n");
    render(&m, a);
    if (update(a, NULL, receive) || count != 27 || memcmp(ram, a, BYTES))
        return 1;
    count = 0;
    if (update(a, a, receive) || count)
        return 1;
    if (active_ghz(2.0, 150, 100) != 3.0 || active_ghz(2, 100, 0) >= 0)
        return 1;
    struct rotation all = DEFAULT_ROTATION, fixed = DEFAULT_ROTATION,
                    custom = DEFAULT_ROTATION;
    if (set_modes(&fixed, "nvme") || set_modes(&custom, "freq,nvme,network") ||
        custom.mask != ((1u << FREQ) | (1u << NVME) | (1u << NETWORK)) ||
        custom.duration != 10 || current_mode(&custom, 9) != FREQ ||
        current_mode(&custom, 10) != NVME || current_mode(&custom, 20) != NETWORK ||
        current_mode(&custom, 30) != FREQ)
        return 1;
    custom.duration = 3;
    if (set_modes(&custom, "zfs,uptime,freq") || current_mode(&custom, 2) != ZFS ||
        current_mode(&custom, 3) != UPTIME || current_mode(&custom, 8) != FREQ ||
        current_mode(&custom, 9) != ZFS)
        return 1;
    const char *bad[] = {"", ",freq", "freq,", "freq,,nvme", "auto,zfs", "temp", "freq,freq"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        if (!set_modes(&custom, bad[i]) || current_mode(&custom, 0) != ZFS)
            return 1;
    if (set_modes(&custom, "auto") || custom.duration != 3 ||
        current_mode(&custom, 12) != ZFS)
        return 1;
    puts("PASS ordered subsets, duration, invalid lists, fixed and auto reset");
    const char *expected[] = {"2.84", "48*C", "1D01H", "85.00/12.00", "ONLINE"};
    for (int sec = 0; sec <= 50; sec++) {
        m.mode = current_mode(&all, sec);
        if ((int)m.mode != sec / 10 % 5 || current_mode(&fixed, sec) != NVME)
            return 1;
        char value[48];
        describe(&m, value, sizeof value);
        if (strcmp(value, expected[m.mode]))
            return 1;
        render(&m, b);
        if (update(b, a, receive) || memcmp(ram, b, BYTES))
            return 1;
        memcpy(a, b, BYTES);
    }
    puts("PASS rotation=10s wrap=50s fixed modes, clock ratio, partial redraw");
    count = 0;
    m.load[0] = 10.31;
    m.load[1] = -1;
    m.load[2] = 0;
    m.cpu = 100;
    m.temp = 70;
    m.ghz = -1;
    m.watts = -1;
    m.memory = 99;
    m.now.tm_min = 59;
    render(&m, b);
    if (update(b, a, receive) || memcmp(ram, b, BYTES))
        return 1;
    printf("PASS full=27 unchanged=0 changed=%d", count);
    for (int i = 0; i < BYTES; i++)
        a[i] = ~b[i];
    count = 0;
    if (update(a, b, receive) || memcmp(ram, a, BYTES))
        return 1;
    printf(" all_tiles=%d\n", count);
    for (int flip = 0; flip <= 1; flip++) {
        beastie_init(flip);
        memset(a, 0, BYTES);
        beastie_draw(a, 0);
        memcpy(ram, a, BYTES);
        count = 0;
        for (unsigned tick = 1; tick <= 240; tick++) {
            memset(b, 0, BYTES);
            beastie_draw(b, tick);
            if (beastie_step(a, tick - 1, tick, receive) || memcmp(ram, b, BYTES) ||
                memcmp(a, b, BYTES) || count != (int)tick)
                return 1;
        }
        count = 0;
        if (beastie_step(a, 0, 0, receive) || count || beastie_step(a, 0, 120, receive) ||
            count != 2)
            return 1;
        beastie_draw(b, 120);
        if (memcmp(ram, b, BYTES))
            return 1;
        printf("PASS Beastie flip=%d 240 ticks, one report/tick, delayed frame recovery\n",
               flip);
    }
    return 0;
}
