// vibebridge: game rumble for the Anbernic RG477V on GammaOS Next.
//
// GammaOS's gammapad forwards rumble to an input device named "sc27xx:vibrator"
// (the Unisoc PMIC vibrator on the RG406V/T820 builds). The RG477V is MediaTek
// and its motor is an LED-class "regulator-vibrator" at /sys/class/leds/vibrator,
// so game rumble went nowhere. This creates a uinput force-feedback device with
// that name and drives the motor at the sysfs node. Strength = motor voltage: the
// driver's vib_voltage_set picks the regulator voltage (stock is 3.3 V, never exceeded).
// Without that file it falls back to plain on/off.
//
// Build: aarch64-linux-gnu-gcc -static -O2 -Wall -o vibebridge vibebridge.c
// Usage: vibebridge [-n name] [-t threshold 0-65535] [-b] [-v]   (-b = on/off only)

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define LED "/sys/class/leds/vibrator/"
#define VOLT "/sys/devices/platform/soc/soc:regulator-vibrator/vib_voltage_set"
#define FULL_UV 3300000  // stock motor voltage; always restored when the motor stops
#define OFF_MS 120       // the driver switches the motor off ~50 ms late; restore the voltage after that
#define KICK_MS 40       // full voltage first, so a weak rumble gets the motor spinning
#define MAX_FX 16        // effects we accept (ids 0-15, same as gammapad's own)
#define KERNEL_FX 96     // effects the kernel may offer us, see "pending"
#define REPEAT_MS 250    // gammapad resends "play" every 100 ms: that's no new rumble
#define CHUNK_MS 2000   // motor runs in chunks; re-armed while an effect is still playing
#define MAX_PLAY_MS 8000 // safety cap: an endless effect (length 0) stops 8 s after its last "play"

struct fx { int used; unsigned strength; unsigned length_ms; unsigned delay_ms; };
static struct fx fx[MAX_FX];
static long long play_until[MAX_FX];  // ms timestamp, 0 = not playing; -1 = infinite
static long long play_from[MAX_FX];
static long long last_play[MAX_FX];   // time of the last "play" event, to spot repeats
// gammapad only frees its effects after a minute of idle. Once all 16 are taken its upload fails
// and it plays effect <its own id> instead: an old one. So ids 16+ are refused, but remembered
// here, and the next play uses them.
static struct fx pending;
static int verbose, motor_on;
static unsigned threshold = 0x1800;   // ignore very weak rumble
static unsigned gain = 0xffff;
static volatile sig_atomic_t stop;
static int use_volt = 1, cur_uv = -1;
static long long kick_until, restore_at;

// The regulator only has fixed steps; below 2.0 V the motor is barely felt (tested 2026-11-24).
static const struct { unsigned min_strength; int uv; } steps[] = {
    { 0xc000, 3300000 }, { 0x9000, 3000000 }, { 0x5000, 2700000 }, { 0, 2000000 },
};

static void logv(const char *f, ...) {
    if (!verbose) return;
    va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a);
}

static long long now_ms(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

static void wrp(const char *p, const char *val) {
    int fd = open(p, O_WRONLY);
    if (fd < 0) { logv("open %s: %s\n", p, strerror(errno)); return; }
    if (write(fd, val, strlen(val)) < 0) logv("write %s: %s\n", p, strerror(errno));
    close(fd);
}

static void wr(const char *file, const char *val) {
    char p[128]; snprintf(p, sizeof p, LED "%s", file); wrp(p, val);
}

static void volt(int uv) {
    if (!use_volt || uv == cur_uv) return;
    char d[16]; snprintf(d, sizeof d, "%d", uv);
    wrp(VOLT, d); cur_uv = uv; logv("volt %d\n", uv);
}

static int level_uv(unsigned strength) {
    unsigned i = 0;
    while (strength < steps[i].min_strength) i++;
    return steps[i].uv;
}

static void motor(int on) {
    if (on) {
        char d[16]; snprintf(d, sizeof d, "%d", CHUNK_MS + 200);
        wr("state", "1");  // 0 after boot until the vibrator HAL sets it: then "activate" would work backwards
        wr("duration", d); wr("activate", "1");
    } else if (motor_on) {
        wr("activate", "0");
        restore_at = now_ms() + OFF_MS;
    }
    if (on != motor_on) logv("motor %s\n", on ? "ON" : "off");
    motor_on = on;
}

static unsigned effect_strength(const struct ff_effect *e) {
    unsigned s = 0;
    switch (e->type) {
    case FF_RUMBLE:
        s = e->u.rumble.strong_magnitude > e->u.rumble.weak_magnitude
                ? e->u.rumble.strong_magnitude : e->u.rumble.weak_magnitude;
        break;
    case FF_PERIODIC: s = (unsigned)abs(e->u.periodic.magnitude) * 2; break;
    case FF_CONSTANT: s = (unsigned)abs(e->u.constant.level) * 2; break;
    default: s = 0xffff;
    }
    return s > 0xffff ? 0xffff : s;
}

// Decide motor state from all playing effects; returns ms until the next change (or -1).
static int update(void) {
    long long t = now_ms(); long long next = -1; unsigned best = 0; int want = 0;
    for (int i = 0; i < MAX_FX; i++) {
        if (!play_until[i]) continue;
        if (play_until[i] > 0 && t >= play_until[i]) { play_until[i] = 0; continue; }
        if (t < play_from[i]) { long long w = play_from[i] - t; if (next < 0 || w < next) next = w; continue; }
        unsigned s = (unsigned long long)fx[i].strength * gain / 0xffff;
        if (s >= threshold) { want = 1; if (s > best) best = s; }
        if (play_until[i] > 0) { long long w = play_until[i] - t; if (next < 0 || w < next) next = w; }
    }
    if (want) {
        int uv = level_uv(best);
        if (!motor_on) kick_until = t + KICK_MS;
        if (t < kick_until) {
            if (next < 0 || kick_until - t < next) next = kick_until - t;
            uv = FULL_UV;
        }
        volt(uv);
    }
    motor(want);
    if (want) restore_at = 0;
    else if (restore_at) {  // touch haptics (vibrator HAL) use the same motor: back to stock voltage
        long long w = restore_at - now_ms();
        if (w <= 0) { volt(FULL_UV); restore_at = 0; }
        else if (next < 0 || w < next) next = w;
    }
    if (want && (next < 0 || next > CHUNK_MS)) { motor(1); next = CHUNK_MS; }  // re-arm chunk
    return next < 0 ? -1 : (int)next;
}

static void on_sig(int s) { (void)s; stop = 1; }

int main(int argc, char **argv) {
    const char *name = "sc27xx:vibrator"; int c;
    while ((c = getopt(argc, argv, "n:t:bv")) != -1) {
        if (c == 'n') name = optarg;
        else if (c == 't') threshold = (unsigned)strtoul(optarg, 0, 0);
        else if (c == 'b') use_volt = 0;
        else if (c == 'v') verbose = 1;
        else { fprintf(stderr, "usage: %s [-n name] [-t threshold] [-b] [-v]\n", argv[0]); return 2; }
    }
    signal(SIGTERM, on_sig); signal(SIGINT, on_sig);

    int fd = open("/dev/uinput", O_RDWR | O_NONBLOCK);
    if (fd < 0) { perror("open /dev/uinput"); return 1; }
    ioctl(fd, UI_SET_EVBIT, EV_FF);
    int caps[] = { FF_RUMBLE, FF_PERIODIC, FF_SINE, FF_SQUARE, FF_TRIANGLE, FF_CONSTANT, FF_GAIN };
    for (unsigned i = 0; i < sizeof caps / sizeof *caps; i++) ioctl(fd, UI_SET_FFBIT, caps[i]);

    struct uinput_setup us; memset(&us, 0, sizeof us);
    us.id.bustype = BUS_HOST; us.id.vendor = 0x0e8d; us.id.product = 0x477f; us.id.version = 1;
    snprintf(us.name, sizeof us.name, "%s", name);
    us.ff_effects_max = KERNEL_FX;
    if (ioctl(fd, UI_DEV_SETUP, &us) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) { perror("uinput create"); return 1; }
    if (access(VOLT, W_OK) < 0) use_volt = 0;
    motor_on = 1; wr("state", "1"); motor(0); restore_at = 0; volt(FULL_UV);  // known state: motor off, stock voltage
    fprintf(stderr, "vibebridge: '%s' ready (threshold %#x, cap %d ms, %s)\n", name, threshold, MAX_PLAY_MS,
            use_volt ? "variable strength" : "on/off only");

    int timeout = -1;
    while (!stop) {
        struct pollfd p = { fd, POLLIN, 0 };
        int r = poll(&p, 1, timeout);
        if (r < 0 && errno != EINTR) break;
        struct input_event ev;
        while (read(fd, &ev, sizeof ev) == sizeof ev) {
            if (ev.type == EV_UINPUT && ev.code == UI_FF_UPLOAD) {
                struct uinput_ff_upload up; memset(&up, 0, sizeof up); up.request_id = ev.value;
                if (ioctl(fd, UI_BEGIN_FF_UPLOAD, &up) < 0) continue;
                int id = up.effect.id;
                struct fx n = { 1, effect_strength(&up.effect), up.effect.replay.length, up.effect.replay.delay };
                logv("upload id=%d type=%#x strength=%#x len=%u\n", id, up.effect.type, n.strength, n.length_ms);
                if (id >= 0 && id < MAX_FX) { fx[id] = n; last_play[id] = 0; pending.used = 0; up.retval = 0; }
                else { pending = n; up.retval = -ENOSPC; }
                ioctl(fd, UI_END_FF_UPLOAD, &up);
            } else if (ev.type == EV_UINPUT && ev.code == UI_FF_ERASE) {
                struct uinput_ff_erase er; memset(&er, 0, sizeof er); er.request_id = ev.value;
                if (ioctl(fd, UI_BEGIN_FF_ERASE, &er) < 0) continue;
                if (er.effect_id < MAX_FX) { fx[er.effect_id].used = 0; play_until[er.effect_id] = 0; }
                er.retval = 0;
                ioctl(fd, UI_END_FF_ERASE, &er);
            } else if (ev.type == EV_FF && ev.code == FF_GAIN) {
                gain = (unsigned)ev.value & 0xffff;
            } else if (ev.type == EV_FF && ev.code < MAX_FX) {
                int id = ev.code;
                if (ev.value > 0 && pending.used) { fx[id] = pending; pending.used = 0; last_play[id] = 0; }
                if (ev.value > 0 && fx[id].used) {
                    long long t = now_ms();
                    int repeat = last_play[id] && t - last_play[id] < REPEAT_MS;
                    last_play[id] = t;
                    if (!repeat || !fx[id].length_ms) {
                        play_from[id] = t + (repeat ? 0 : fx[id].delay_ms);
                        long long len = fx[id].length_ms
                            ? (long long)fx[id].length_ms * ev.value : MAX_PLAY_MS;
                        if (len > MAX_PLAY_MS) len = MAX_PLAY_MS;
                        play_until[id] = play_from[id] + len;
                        logv("play id=%d x%d strength=%#x\n", id, ev.value, fx[id].strength);
                    }
                } else {
                    // gammapad resends "stop" constantly while idle; only log real stops
                    if (play_until[id]) logv("stop id=%d\n", id);
                    play_until[id] = 0; last_play[id] = 0;
                }
            }
        }
        timeout = update();
    }
    motor(0); usleep(OFF_MS * 1000); volt(FULL_UV);
    ioctl(fd, UI_DEV_DESTROY);
    close(fd);
    return 0;
}
