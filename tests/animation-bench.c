/* CPU cost of drawing and packing reports, excluding USB, sleeps and sensors.
 * Build from the project directory with the command in README.md. */
#include "../panel.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned reports;
static int consume(uint8_t *report)
{
    if (report[1] != 0xa2 || report[6] != 25 || report[7] > 43)
        return -1;
    reports++;
    return 0;
}

static double cpu_time(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts)) {
        perror("clock_gettime");
        exit(1);
    }
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

int main(void)
{
    static uint8_t frame[BYTES];
    const unsigned steps = 240 * 5000;
    beastie_init(0);
    beastie_draw(frame, 0);
    double start = cpu_time();
    for (unsigned i = 0; i < steps; i++)
        if (beastie_step(frame, i, i + 1, consume))
            return 1;
    double elapsed = cpu_time() - start;
    printf("%u reports, %.3f us/frame (render and encode only)\n",
           reports, elapsed * 1e6 / steps);
    return reports != steps;
}
