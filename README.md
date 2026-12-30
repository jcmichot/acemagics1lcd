# acemagics1lcd

**A native FreeBSD system monitor for the ACEMAGIC S1 front display.**

The `s1lcd` command displays CPU temperature, memory use, package power,
local time, CPU utilization and load averages on the S1's 170 × 320 LCD.
The lower right field can stay fixed or cycle through a list of measurements.
The monitor runs in C on a headless FreeBSD host using base system libraries.

<p align="center">
  <img src="docs/acemagics1lcd-stable.gif" width="340" height="640" alt="Beastie walking above the CPU power gauge and striking the divider with a hammer">
</p>

The animation shows the LCD renderer with sample readings. Beastie is
[enabled by default](#beastie-animation). Use `-B` for a static display.

[Compare all five display modes](docs/modes.png) or select a mode below
to see its screenshot.

| Mode | Lower right field | Data source |
| --- | --- | --- |
| [freq](docs/freq.png) | CPU frequency in GHz | Intel APERF/MPERF or dev.cpu.0.freq |
| [nvme](docs/nvme.png) | Composite temperature in °C | SMART health log on /dev/nvme0 |
| [uptime](docs/uptime.png) | Hours and minutes, then days and hours | CLOCK_UPTIME |
| [network](docs/network.png) | RX and TX in decimal MB/s | Interface byte counters |
| [zfs](docs/zfs.png) | Health of imported pools | libzfs |

## Build and install

The target is an ACEMAGIC S1 N97 running FreeBSD 14.5 or 15.2 on amd64.
The display uses USB ID `04d9:fd01` and interface 1. Building requires the
FreeBSD C toolchain, make, libusb, libzfs, libc and libm.

From the project directory, build and run the tests without a display.

```sh
make
make test
./s1lcd -d demo.ppm -m network
```

As root, install the program and load the standard Intel sensor modules.

```sh
make install
kldload -n coretemp
kldload -n cpuctl
/usr/local/bin/s1lcd -C
/usr/local/bin/s1lcd -n
```

| Installed file | Purpose |
| --- | --- |
| `/usr/local/bin/s1lcd` | Monitor and command-line utility |
| `/usr/local/etc/s1lcd.conf` | Local settings, created only when absent |
| `/usr/local/etc/s1lcd.conf.sample` | Current example, refreshed on each install |
| `/usr/local/etc/rc.d/s1lcd` | FreeBSD service script |

For an upgrade, stop the running service before installing and restart it
after checking the settings. An older copy under `/usr/local/sbin` is left
untouched. Check `command -v s1lcd` if an interactive shell still runs it.
To stage an installation use `make install DESTDIR=/tmp/stage`.

## Configuration

Settings are applied in this order, with the last layer taking priority.

1. Built-in defaults
2. `/usr/local/etc/s1lcd.conf` or the file selected with `-c`
3. Command-line options, including the service's `s1lcd_flags`

The [sample file](s1lcd.conf) contains the defaults. This example displays
frequency, SSD temperature and traffic on re0 for five seconds each.

```ini
modes = freq,nvme,network
rotation = 5
interval = 2
interface = re0
reverse = no
beastie = yes
```

| Key | Default | Option | Meaning |
| --- | --- | --- | --- |
| `modes` | `auto` | `-m` | One field, an ordered comma-separated list or the full cycle |
| `rotation` | `10` | `-R` | Positive whole seconds per field |
| `interval` | `2` | `-i` | Refresh delay from 1 to 60 seconds |
| `interface` | `auto` | `-I` | First UP non-loopback interface or an explicit name |
| `reverse` | `no` | `-r` / `-u` | Rotate 180 degrees or restore upright orientation |
| `beastie` | `yes` | `-b` / `-B` | Enable or disable the animated daemon |

Use one assignment per line. A hash starts a comment. Names in a list
must be distinct and contain no spaces. The default cycle starts with
frequency and follows the table order above. A single mode stays fixed.
A rotation boundary triggers a refresh even when the interval is longer.
The schedule uses a monotonic clock. USB transfer time can delay a visible
change. Missing values appear as `--` and retain their time slot.

An absent default file uses built-in settings when running directly.
An unreadable file, missing explicit file, unknown key or invalid value
stops startup. Fix invalid settings before applying overrides.
Use `-C` to check the merged settings without opening the USB device.

```sh
s1lcd -C
s1lcd -c /tmp/lab.conf -C -m nvme,zfs -R 15
s1lcd -c /dev/null -C
s1lcd -w -m freq,nvme,network -R 5 -I re0
```

## Beastie animation

To disable the animation, set `beastie = no` in `/usr/local/etc/s1lcd.conf` and restart the service.
The default is on, including with older configuration files that omit this key. Use `-b` to enable it or `-B` to disable it for one run.
The last of these flags wins, including in `s1lcd_flags`. Check with
`s1lcd -C -b`. The two PPM export modes show a single hammer strike.
Text monitoring with `-w` does not run the animation.

To preview the animation on the LCD before installation, stop any running
instance and run `./s1lcd -b` from the build directory. Press Ctrl-C before
restarting the installed service.

The 20 poses in `sprites.h` are adapted from the [FreeBSD daemon with a hammer](https://www.freebsd.org/gifs/daemon_hammer.jpg). The monitor prepares them in both directions in
RGB565 at startup. A crossing takes 12 seconds, with a strike every two
seconds. The full loop takes 24 seconds at a target of ten frames per second.
Each normal step sends one partial USB report. The program sleeps between
deadlines and skips missed poses if a transfer takes too long. Sensor reads
and field rotation keep their own schedules. The GIF is a demo captured
from the renderer at double size. Runtime requires no external artwork.

## Run as a service

```sh
sysrc s1lcd_enable=YES
service s1lcd configtest
service s1lcd start
service s1lcd status
```

After editing the file, check it before restarting.

```sh
service s1lcd configtest && service s1lcd restart
```

The service requires its configuration file. Optional settings in
`/etc/rc.conf` can select an alternate file or override individual fields.

```sh
s1lcd_config="/usr/local/etc/s1lcd.conf"
s1lcd_flags="-I re0 -R 8"
```

Clear old `s1lcd_flags` if they override the file unexpectedly. The service
validates settings before launching daemon(8). The supervisor retries
after ten seconds on failure. Stop it with `service s1lcd stop` before
starting another instance that controls the LCD. To load the Intel
modules at boot, add coretemp and cpuctl to the existing kld_list.

## Console and image output

| Command | Result |
| --- | --- |
| `s1lcd -n` | One live reading after a one-second baseline |
| `s1lcd -w` | Continuous readings with the same rotation as the LCD |
| `s1lcd -p live.ppm` | A live snapshot and one console reading |
| `s1lcd -d demo.ppm -m zfs` | A reproducible example without sensors |
| `s1lcd -t` | Built-in checks of measurement logic, redraws and USB packet encoding |

These commands leave the panel alone. Single snapshots use the first
selected field. Console diagnostics use negative values for unavailable
core readings. The monitor needs access to USB, cpuctl and NVMe for full
telemetry. Keep hardware device permissions restricted.

## Measurement details

CPU temperature is the arithmetic mean of valid core readings, rounded once.
CPU utilization uses the non-idle fraction of aggregate kern.cp_time deltas.
Frequency uses the ratio of summed APERF and MPERF deltas scaled by
machdep.tsc_freq. The fallback frequency reported by the OS for CPU 0 may
differ from measured active frequency. The console identifies the source.

Power comes from Intel RAPL package energy deltas. Memory use excludes
free and inactive pages. ZFS ARC is not separately subtracted. The bottom
row shows system load averages for 1, 5 and 15 minutes. ZFS prioritizes
a non-ONLINE pool over ONLINE and a failure over DEGRADED.

The initial frame is followed by heartbeat packets and updates to changed
rectangles. The implementation uses RGB565 and the
[documented S1 USB protocol](https://github.com/tjaworski/AceMagic-S1-LED-TFT-Linux).

## Measuring animation overhead

This optional benchmark runs 5,000 loops without waiting. It measures
process CPU time for the animation and USB packet construction only.

```sh
cc -O2 tests/animation-bench.c beastie.c panel.c metrics.c -lzfs -lm -o /tmp/s1bench
/tmp/s1bench
```

For an end-to-end comparison, stop any running instance first. Run each
command separately on the same machine and compare user and system CPU time.
Both runs use the same sensors and a two-second refresh interval.

```sh
/usr/bin/time -p timeout 120 ./s1lcd -m freq -i 2 -b
/usr/bin/time -p timeout 120 ./s1lcd -m freq -i 2 -B
```

A timeout status of 124 is expected after each two-minute run.
