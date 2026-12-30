#include "config.h"
static int watch;
#include <err.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* FreeBSD reports tenths of kelvin. Round only after averaging. */
void add_temperature(struct metrics *m, int value)
{
    if (value < 2732 || value >= 4232)
        return;
    m->total_deci_c += value - 2732;
    m->sensors++;
    m->temp = (int)lround(m->total_deci_c / (10.0 * m->sensors));
}

#ifdef __FreeBSD__
#include <fcntl.h>
#include <libusb.h>
#include <signal.h>
#include <sys/cpuctl.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/sysctl.h>
#include <sys/types.h>

static volatile sig_atomic_t stopping;
static void stop(int sig)
{
    (void)sig;
    stopping = 1;
}
static struct rotation rotation = DEFAULT_ROTATION;
static int fd = -1;
static int number(const char *key)
{
    int v;
    size_t len = sizeof v;
    return sysctlbyname(key, &v, &len, NULL, 0) || len != sizeof v ? -1 : v;
}
/* Read-only access to the first Intel package. */
static int msr(int reg, uint32_t *value)
{
    cpuctl_msr_args_t args = {.msr = reg};
    if (fd < 0 || ioctl(fd, CPUCTL_RDMSR, &args) < 0)
        return -1;
    *value = (uint32_t)args.data;
    return 0;
}
static double power(void)
{
    static uint32_t previous;
    static double last;
    struct timespec ts;
    uint32_t unit, energy;
    if (msr(0x606, &unit) || msr(0x611, &energy) || clock_gettime(CLOCK_MONOTONIC, &ts))
        return -1;
    double now = ts.tv_sec + ts.tv_nsec * 1e-9;
    /* Unsigned subtraction handles one rollover of PKG_ENERGY_STATUS. */
    double w =
        last && now > last
            ? ldexp((double)(energy - previous), -(int)((unit >> 8) & 31)) / (now - last)
            : -1;
    previous = energy;
    last = now;
    return w <= 999 ? w : -1;
}
static int usage_cpu(void)
{
    static long old[CPUSTATES];
    static int ready;
    long ticks[CPUSTATES], total = 0;
    size_t len = sizeof ticks;
    if (sysctlbyname("kern.cp_time", ticks, &len, NULL, 0) || len != sizeof ticks)
        return -1;
    for (int i = 0; i < CPUSTATES; i++)
        total += ticks[i] - old[i];
    long busy = total - (ticks[CP_IDLE] - old[CP_IDLE]);
    memcpy(old, ticks, sizeof ticks);
    if (!ready) {
        ready = 1;
        return -1;
    }
    return total > 0 && busy >= 0 && busy <= total ? (int)lround(100.0 * busy / total) : -1;
}
static void sample(struct metrics *m)
{
    m->cpu = usage_cpu();
    m->watts = power();
    int pages = number("vm.stats.vm.v_page_count"),
        freepages = number("vm.stats.vm.v_free_count"),
        inactive = number("vm.stats.vm.v_inactive_count");
    long used = (long)pages - freepages - inactive;
    m->memory = pages > 0 && freepages >= 0 && inactive >= 0 && used >= 0
                    ? (int)lround(100.0 * used / pages)
                    : -1;
    int available = getloadavg(m->load, 3);
    for (int i = available < 0 ? 0 : available; i < 3; i++)
        m->load[i] = -1;
    m->temp = -1;
    m->sensors = 0;
    m->total_deci_c = 0;
    int n = number("hw.ncpu");
    for (int i = 0; i < n; i++) {
        char key[64];
        snprintf(key, sizeof key, "dev.cpu.%d.temperature", i);
        add_temperature(m, number(key));
    }
    read_metrics(m, rotation.mask);
    time_t now = time(NULL);
    localtime_r(&now, &m->now);
}
static libusb_device_handle *dev;
static int send_report(uint8_t *b)
{
    int sent = 0;
    int rc = libusb_interrupt_transfer(dev, 0x02, b, REPORT, &sent, 12000);
    if (rc || sent != REPORT) {
        warnx("USB %02x: %s (%d/%d)", b[1], libusb_error_name(rc), sent, REPORT);
        return -1;
    }
    return 0;
}
static int heartbeat(int cmd)
{
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    uint8_t b[REPORT] = {0x55, 0xa1, cmd, tm.tm_hour, tm.tm_min, tm.tm_sec};
    return send_report(b);
}
/* Verify interface and endpoint before taking ownership. Never touch HID 0. */
static int valid_panel(void)
{
    struct libusb_config_descriptor *cfg;
    if (libusb_get_active_config_descriptor(libusb_get_device(dev), &cfg))
        return 0;
    int ok = 0;
    for (int i = 0; i < cfg->bNumInterfaces; i++) {
        const struct libusb_interface *iface = &cfg->interface[i];
        for (int j = 0; j < iface->num_altsetting; j++) {
            const struct libusb_interface_descriptor *d = iface->altsetting + j;
            if (d->bInterfaceNumber != 1 || d->bInterfaceClass != 3 ||
                d->bAlternateSetting != 0)
                continue;
            for (int k = 0; k < d->bNumEndpoints; k++) {
                const struct libusb_endpoint_descriptor *ep = d->endpoint + k;
                if (ep->bEndpointAddress == 2 && (ep->bmAttributes & 3) == 3)
                    ok = 1;
            }
        }
    }
    libusb_free_config_descriptor(cfg);
    return ok;
}
static double seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static void report(const struct metrics *m)
{
    char value[64];
    describe(m, value, sizeof value);
    printf("CPU=%d%% RAM=%d%% TEMP=%dC SENSORS=%d PACKAGE=%.2fW LOAD=%.2f,%.2f,%.2f %s=%s",
           m->cpu, m->memory, m->temp, m->sensors, m->watts, m->load[0], m->load[1],
           m->load[2], modes[m->mode], value);
    if (m->mode == FREQ)
        printf(" GHz [%s]", m->source);
    if (m->mode == NETWORK)
        printf(" MB/s RX/TX [%s]", m->nic);
    puts("");
    fflush(stdout);
}
static int display(int flip, int interval, int animate)
{
    static uint8_t frame[BYTES], old[BYTES];
    int rc = -1, claimed = 0, detached = 0, first = 1;
    if (!watch) {
        dev = libusb_open_device_with_vid_pid(NULL, 0x04d9, 0xfd01);
        if (!dev) {
            warnx("Cannot open 04d9:fd01. Check usbconfig and permissions");
            return -1;
        }
        if (!valid_panel()) {
            warnx("Unexpected USB descriptor");
            goto done;
        }
        if (libusb_kernel_driver_active(dev, 1) == 1) {
            if (libusb_detach_kernel_driver(dev, 1)) {
                warnx("Cannot detach interface 1");
                goto done;
            }
            detached = 1;
        }
        int status = libusb_claim_interface(dev, 1);
        if (status) {
            warnx("Claim interface 1: %s", libusb_error_name(status));
            goto done;
        }
        claimed = 1;
        uint8_t orientation[REPORT] = {0x55, 0xa1, 0xf1, 2};
        if (send_report(orientation) || heartbeat(0xf3) || heartbeat(0xf2))
            goto done;
    }
    unsigned tick = 0;
    animate = animate && !watch;
    if (animate)
        beastie_init(flip);
    double start = seconds(), next_beat = start + 1;
    while (!stopping) {
        double elapsed = seconds() - start;
        unsigned long slot = (unsigned long)elapsed / rotation.duration;
        struct metrics m = {.mode = current_mode(&rotation, (unsigned long)elapsed)};
        sample(&m);
        if (!watch) {
            render(&m, frame);
            if (flip)
                for (int i = 0; i < BYTES / 2; i += 2)
                    for (int k = 0; k < 2; k++) {
                        int j = BYTES - 2 - i + k;
                        uint8_t tmp = frame[i + k];
                        frame[i + k] = frame[j];
                        frame[j] = tmp;
                    }
            if (animate)
                beastie_draw(frame, tick);
        }
        if (watch) {
            printf("t=%.1f ", elapsed);
            report(&m);
        } else if (update(frame, first ? NULL : old, send_report))
            goto done;
        if (!watch)
            memcpy(old, frame, BYTES);
        if (first && !watch) {
            start = seconds();
            next_beat = start + 1;
        }
        first = 0;
        double due = seconds() + interval;
        if (rotation.count > 1)
            due = fmin(due, start + (double)rotation.duration * (slot + 1));

        /* Sleep to the earliest deadline. USB latency never creates a queue
         * of old frames. Sensor sampling stays independent of animation. */
        while (!stopping) {
            double now = seconds();
            if (!watch && now >= next_beat) {
                if (heartbeat(0xf2))
                    goto done;
                next_beat = start + floor(now - start) + 1;
                continue;
            }
            double wake = watch ? due : fmin(due, next_beat);
            if (animate) {
                double position = floor((now - start) * 10);
                unsigned current = (unsigned)fmod(position, 240);
                if (current != tick) {
                    if (beastie_step(old, tick, current, send_report))
                        goto done;
                    tick = current;
                    now = seconds();
                }
                wake = fmin(wake, start + (position + 1) / 10);
            }
            if (now >= due)
                break;
            if (wake > now) {
                double delay = wake - now;
                struct timespec nap = {(time_t)delay, (long)((delay - floor(delay)) * 1e9)};
                nanosleep(&nap, NULL);
            }
        }
    }
    rc = 0;
done:
    if (claimed)
        libusb_release_interface(dev, 1);
    if (detached)
        libusb_attach_kernel_driver(dev, 1);
    if (!watch)
        libusb_close(dev);
    return rc;
}
#endif

int main(int argc, char **argv)
{
    int ch, probe = 0, check = 0, test = 0;
    const char *path = NULL, *demo = NULL, *file = NULL;
    const char *keys[] = {"modes", "rotation", "interval", "interface", "reverse", "beastie"};
    const char *overrides[sizeof keys / sizeof *keys] = {0};
    struct options settings = DEFAULT_OPTIONS;
    /* Hold command-line overrides until the selected file has been read.
     * This keeps precedence independent of where -c occurs. */
    while ((ch = getopt(argc, argv, "bBc:Crum:R:I:i:np:d:tw")) != -1)
        switch (ch) {
        case 'b':
        case 'B':
            overrides[5] = ch == 'b' ? "yes" : "no";
            break;
        case 'c':
            file = optarg;
            break;
        case 'C':
            check = 1;
            break;
        case 't':
            test = 1;
            break;
        case 'd':
            demo = optarg;
            break;
        case 'w':
            watch = 1;
            break;
        case 'm':
            overrides[0] = optarg;
            break;
        case 'R':
            overrides[1] = optarg;
            break;
        case 'i':
            overrides[2] = optarg;
            break;
        case 'I':
            overrides[3] = optarg;
            break;
        case 'r':
            overrides[4] = "yes";
            break;
        case 'u':
            overrides[4] = "no";
            break;
        case 'n':
            probe = 1;
            break;
        case 'p':
            path = optarg;
            probe = 1;
            break;
        default:
            goto usage;
        }
    if (optind != argc || probe + watch + check + test + (demo != NULL) > 1)
        goto usage;
    if (test)
        return selftest();
    if (config_load(&settings, file ? file : CONFIG_PATH, file != NULL))
        return 2;
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
        if (overrides[i] && option_set(&settings, keys[i], overrides[i]))
            errx(2, "invalid %s: %s", keys[i], overrides[i]);
    }
    if (check) {
        config_print(&settings);
        return 0;
    }
    struct rotation selected = settings.rotation;
    if (demo) {
        struct metrics d = {
            .temp = 45,
            .memory = 28,
            .cpu = 32,
            .watts = 6.4,
            .now = {.tm_year = 126, .tm_mon = 11, .tm_mday = 30, .tm_hour = 16, .tm_min = 38},
            .load = {0.99, 1.22, 1.18},
            .mode = current_mode(&selected, 0),
            .ghz = 2.84,
            .nvme = 48,
            .uptime = 12 * 86400 + 14 * 3600,
            .rx = 85.2,
            .tx = 12.4,
            .health = "ONLINE"};
        uint8_t frame[BYTES];
        render(&d, frame);
        if (settings.beastie) {
            beastie_init(0);
            beastie_draw(frame, 15);
        }
        return preview(demo, frame) != 0;
    }
#ifdef __FreeBSD__
    rotation = selected;
    interface = settings.nic[0] ? settings.nic : NULL;
    fd = open("/dev/cpuctl0", O_RDONLY);
    struct metrics m = {.mode = current_mode(&rotation, 0)};
    sample(&m);
    sleep(1);
    if (probe) {
        sample(&m);
        report(&m);
        if (path) {
            uint8_t frame[BYTES];
            render(&m, frame);
            if (settings.beastie) {
                beastie_init(0);
                beastie_draw(frame, 15);
            }
            if (preview(path, frame))
                err(1, "%s", path);
        }
        return 0;
    }
    signal(SIGINT, stop);
    signal(SIGTERM, stop);
    if (!watch && libusb_init(NULL))
        errx(1, "libusb_init failed");
    int result = display(settings.reverse, settings.interval, settings.beastie);
    if (!watch)
        libusb_exit(NULL);
    return result != 0;
#else
    (void)path;
#endif

usage:
    fprintf(
        stderr,
        "usage: s1lcd [-c file] [-C] [-r | -u] [-b | -B] [-i seconds] [-m mode[,mode...]] "
        "[-R seconds] [-I "
        "interface]\n             [-n | -w | -p live.ppm | -d demo.ppm | -t]\n"
        "modes: auto (default) or a list from freq,nvme,uptime,network,zfs\n");
    return 2;
}
