#include "panel.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

const char *const modes[] = {"freq", "nvme", "uptime", "network", "zfs", "auto"};
const char *interface;
/* Parse atomically. The order and duration options are independent. */
int set_modes(struct rotation *r, const char *list)
{
    struct rotation next = DEFAULT_ROTATION;
    next.duration = r->duration;
    if (strcmp(list, "auto")) {
        next.mask = next.count = 0;
        for (;;) {
            size_t len = strcspn(list, ",");
            unsigned i = 0;
            while (i < AUTO && (strlen(modes[i]) != len || strncmp(list, modes[i], len)))
                i++;
            if (i == AUTO || (next.mask & (1u << i)))
                return -1;
            next.order[next.count++] = i;
            next.mask |= 1u << i;
            if (!list[len])
                break;
            list += len + 1;
        }
    }
    *r = next;
    return 0;
}

enum mode current_mode(const struct rotation *r, unsigned long elapsed)
{
    return r->order[(elapsed / r->duration) % r->count];
}

/* Ratio of total counter deltas weights each logical CPU by time active. */
double active_ghz(double base, double aperf, double mperf)
{
    if (base <= 0 || mperf <= 0 || aperf <= 0)
        return -1;
    double ghz = base * aperf / mperf;
    return ghz > 0 && ghz < 10 ? ghz : -1;
}

void describe(const struct metrics *m, char *buf, size_t len)
{
    snprintf(buf, len, "--");
    switch (m->mode) {
    case FREQ:
        if (m->ghz > 0)
            snprintf(buf, len, "%.2f", m->ghz);
        break;
    case NVME:
        if (m->nvme >= 0)
            snprintf(buf, len, "%d*C", m->nvme);
        break;
    case UPTIME:
        if (m->uptime >= 86400)
            snprintf(buf, len, "%ldD%02ldH", m->uptime / 86400, m->uptime / 3600 % 24);
        else if (m->uptime >= 0)
            snprintf(buf, len, "%02ld:%02ld", m->uptime / 3600, m->uptime / 60 % 60);
        break;
    case NETWORK:
        if (m->rx >= 0 && m->tx >= 0)
            snprintf(buf, len, "%.2f/%.2f", m->rx, m->tx);
        break;
    case ZFS:
        if (m->health[0])
            snprintf(buf, len, "%s", m->health);
        break;
    default:
        break;
    }
}

#ifdef __FreeBSD__
#include <dev/nvme/nvme.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdlib.h>
#include <sys/cpuctl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <unistd.h>

static int read_counter(int fd, int reg, uint64_t *value)
{
    cpuctl_msr_args_t args = {.msr = reg};
    if (ioctl(fd, CPUCTL_RDMSR, &args) < 0)
        return -1;
    *value = args.data;
    return 0;
}
static void frequency(struct metrics *m)
{
    struct pair {
        uint64_t a, b;
        int valid;
    };
    static struct pair *prev;
    static int n;
    uint64_t hz = 0;
    size_t size = sizeof hz;
    if (!prev) {
        n = (int)sysconf(_SC_NPROCESSORS_CONF);
        if (n < 1 || n > 4096)
            return;
        prev = calloc(n, sizeof *prev);
        if (!prev)
            return;
    }
    double da = 0, db = 0;
    if (sysctlbyname("machdep.tsc_freq", &hz, &size, NULL, 0) == 0 && hz) {
        for (int i = 0; i < n; i++) {
            char path[40];
            snprintf(path, sizeof path, "/dev/cpuctl%d", i);
            int fd = open(path, O_RDONLY);
            struct pair p = {0};
            p.valid =
                fd >= 0 && !read_counter(fd, 0xe8, &p.a) && !read_counter(fd, 0xe7, &p.b);
            if (fd >= 0)
                close(fd);
            if (p.valid && prev[i].valid && p.a >= prev[i].a && p.b > prev[i].b) {
                da += p.a - prev[i].a;
                db += p.b - prev[i].b;
            }
            prev[i] = p;
        }
    }
    m->ghz = active_ghz(hz / 1e9, da, db);
    if (m->ghz > 0) {
        m->source = "APERF/MPERF";
        return;
    }
    int mhz = 0;
    size = sizeof mhz;
    if (!sysctlbyname("dev.cpu.0.freq", &mhz, &size, NULL, 0) && mhz > 0) {
        m->ghz = mhz / 1000.0;
        m->source = "dev.cpu.0.freq";
    }
}

/* Read the composite temperature from controller zero's SMART log. */
static int temperature(void)
{
    struct nvme_health_information_page page = {0};
    struct nvme_pt_command pt = {0};
    int fd = open("/dev/nvme0", O_RDONLY);
    if (fd < 0)
        return -1;
    pt.cmd.opc = NVME_OPC_GET_LOG_PAGE;
    pt.cmd.nsid = 0xffffffff;
    pt.cmd.cdw10 = htole32(((sizeof page / 4 - 1) << 16) | NVME_LOG_HEALTH_INFORMATION);
    pt.buf = &page;
    pt.len = sizeof page;
    pt.is_read = 1;
    int rc = ioctl(fd, NVME_PASSTHROUGH_CMD, &pt);
    close(fd);
    if (rc || nvme_completion_is_error(&pt.cpl))
        return -1;
    int k = le16toh(page.temperature);
    return k >= 273 && k < 473 ? k - 273 : -1;
}

static void traffic(struct metrics *m)
{
    static char last[IFNAMSIZ];
    static uint64_t rx, tx;
    static double then;
    struct ifaddrs *list;
    if (getifaddrs(&list))
        return;
    for (struct ifaddrs *p = list; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_LINK || !p->ifa_data ||
            !(p->ifa_flags & IFF_UP))
            continue;
        if (interface ? strcmp(interface, p->ifa_name) != 0
                      : (p->ifa_flags & IFF_LOOPBACK) != 0)
            continue;
        struct if_data *d = (struct if_data *)p->ifa_data;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        double now = ts.tv_sec + ts.tv_nsec * 1e-9;
        strlcpy(m->nic, p->ifa_name, sizeof m->nic);
        if (!strcmp(last, p->ifa_name) && now > then && d->ifi_ibytes >= rx &&
            d->ifi_obytes >= tx) {
            m->rx = (d->ifi_ibytes - rx) / (now - then) / 1e6;
            m->tx = (d->ifi_obytes - tx) / (now - then) / 1e6;
        }
        rx = d->ifi_ibytes;
        tx = d->ifi_obytes;
        then = now;
        strlcpy(last, p->ifa_name, sizeof last);
        break;
    }
    freeifaddrs(list);
}

/* The base libzfs.h requires private OpenZFS headers on some installations.
 * Use only public functions with opaque handles. */
typedef struct libzfs_handle libzfs_handle_t;
typedef struct zpool_handle zpool_handle_t;
extern libzfs_handle_t *libzfs_init(void);
extern void libzfs_fini(libzfs_handle_t *);
extern int zpool_iter(libzfs_handle_t *, int (*)(zpool_handle_t *, void *), void *);
extern const char *zpool_get_state_str(zpool_handle_t *);
extern void zpool_close(zpool_handle_t *);
static int pool(zpool_handle_t *zh, void *arg)
{
    struct metrics *m = arg;
    const char *state = zpool_get_state_str(zh);
    if (!state)
        state = "UNKNOWN";
    /* Preserve any failure across the full list of imported pools. */
    if (!m->health[0] || !strcmp(m->health, "ONLINE") ||
        (!strcmp(m->health, "DEGRADED") && strcmp(state, "ONLINE")))
        strlcpy(m->health, state, sizeof m->health);
    zpool_close(zh);
    return 0;
}
static void zfs(struct metrics *m)
{
    if (access("/dev/zfs", F_OK))
        return;
    libzfs_handle_t *h = libzfs_init();
    if (!h)
        return;
    if (zpool_iter(h, pool, m) != 0)
        m->health[0] = 0;
    libzfs_fini(h);
}
void read_metrics(struct metrics *m, unsigned mask)
{
    m->ghz = m->rx = m->tx = -1;
    m->source = "unavailable";
    m->nvme = -1;
    m->uptime = -1;
    m->health[0] = m->nic[0] = 0;
    /* Maintain rate baselines only for fields included in this rotation. */
    if (mask & (1u << FREQ))
        frequency(m);
    if (mask & (1u << NETWORK))
        traffic(m);
    if (m->mode == NVME)
        m->nvme = temperature();
    if (m->mode == ZFS)
        zfs(m);
    struct timespec ts;
    if (!clock_gettime(CLOCK_UPTIME, &ts))
        m->uptime = ts.tv_sec;
}
#endif
