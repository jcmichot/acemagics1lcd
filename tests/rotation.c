#include "../panel.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int tested;
/* Enumerate every ordered nonempty subset. Verify both edges of each slot. */
static void check(unsigned *order, unsigned n, unsigned mask)
{
    if (n) {
        char list[64] = {0};
        for (unsigned i = 0; i < n; i++) {
            if (i)
                strcat(list, ",");
            strcat(list, modes[order[i]]);
        }
        struct rotation r = DEFAULT_ROTATION;
        assert(!set_modes(&r, list) && r.mask == mask && r.count == n);
        for (unsigned duration = 1; duration <= 60; duration++) {
            r.duration = duration;
            for (unsigned slot = 0; slot <= 2 * n; slot++) {
                assert(current_mode(&r, slot * duration) == order[slot % n]);
                assert(current_mode(&r, (slot + 1) * duration - 1) == order[slot % n]);
            }
        }
        tested++;
    }
    for (unsigned i = 0; i < AUTO; i++)
        if (!(mask & (1u << i))) {
            order[n] = i;
            check(order, n + 1, mask | (1u << i));
        }
}
int main(void)
{
    unsigned order[AUTO];
    check(order, 0, 0);
    printf("PASS %d ordered selections, durations 1 through 60 seconds\n", tested);
    return tested != 325;
}
