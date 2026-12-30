#ifndef PANEL_H
#define PANEL_H
#include <stdint.h>
#include <time.h>

enum { WIDTH = 170, HEIGHT = 320, BYTES = WIDTH * HEIGHT * 2, REPORT = 4104 };
enum mode { FREQ, NVME, UPTIME, NETWORK, ZFS, AUTO };
extern const char *const modes[];
extern const char *interface;
struct rotation {
    enum mode order[AUTO];
    unsigned count, mask, duration;
};
#define DEFAULT_ROTATION                                                                     \
    {.order = {FREQ, NVME, UPTIME, NETWORK, ZFS},                                            \
     .count = AUTO,                                                                          \
     .mask = (1u << AUTO) - 1,                                                               \
     .duration = 10}
int set_modes(struct rotation *, const char *);
enum mode current_mode(const struct rotation *, unsigned long elapsed);
struct metrics {
    int temp, memory, cpu;
    double watts;
    struct tm now;
    double load[3];
    int sensors;
    long long total_deci_c;
    enum mode mode;
    double ghz, rx, tx;
    int nvme;
    long uptime;
    char health[16], nic[32];
    const char *source;
};
void add_temperature(struct metrics *, int);
void read_metrics(struct metrics *, unsigned);
void describe(const struct metrics *, char *, size_t);
double active_ghz(double base, double aperf, double mperf);
void render(const struct metrics *, uint8_t *);
int preview(const char *, const uint8_t *);
int update(const uint8_t *, const uint8_t *, int (*)(uint8_t *));
void beastie_init(int flip);
void beastie_draw(uint8_t *, unsigned);
int beastie_step(uint8_t *, unsigned, unsigned, int (*)(uint8_t *));
int send_rect(const uint8_t *, int, int, int, int, int (*)(uint8_t *));
int selftest(void);
#endif
