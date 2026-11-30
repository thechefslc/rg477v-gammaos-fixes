// chargeled: charge indicator LED for the Anbernic RG477V on GammaOS Next.
//
// Anbernic's charger driver exposes power_off_charge_lights ("<led>.<on>", led 0 = red,
// 1 = green), but only their power-off charging app (kpoc_charger) ever writes it, and
// GammaOS doesn't ship that app. So: red while charging, green when full on the charger,
// off when unplugged.
//
// Green: the charger driver grabs the green GPIO (118) at boot and never releases it (driver
// bug), so "1.x" fails. The stock debug module pinctrl-mtk-common-v2_debug gives root a raw pin
// control at /proc/mtk_gpio/soc.pinctrl that ignores ownership: "out 118 1" works (2026-11-30).
// If that file is missing, we fall back to red only (off when full).
//
// v1 was a shell loop with `sleep 5`. With the screen off the SoC deep-sleeps and the
// sleep stops counting, so unplugging left the red LED on until the screen woke up.
// This version waits for the kernel's power_supply uevents (plug, unplug, status and
// capacity changes). They wake the SoC; we hold a wakelock while we set the LED.
// A 60 s timeout re-checks as a fallback (it only counts while awake, which is fine).
#include <errno.h>
#include <stdlib.h>
#include <fcntl.h>
#include <linux/netlink.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define LIGHTS "/sys/devices/platform/charger/power_off_charge_lights"
#define BAT "/sys/class/power_supply/battery"
#define PLUG "/sys/class/power_supply/primary_chg/online"   // 0 unplugged, 1/2/... plugged
#define PINS "/proc/mtk_gpio/soc.pinctrl"
#define GREEN_PIN 118
#define FULL_HOLD 95   // green holds down to this % while plugged in

static int readf(const char *path, char *buf, int n) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    int r = read(fd, buf, n - 1);
    close(fd);
    if (r < 0) return -1;
    buf[r] = 0;
    while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == ' ')) buf[--r] = 0;
    return r;
}

static void writef(const char *path, const char *s) {
    int fd = open(path, O_WRONLY);
    if (fd < 0) return;
    if (write(fd, s, strlen(s)) < 0) {}
    close(fd);
}

static void stamp(void) {
    char t[32]; time_t now = time(NULL);
    strftime(t, sizeof t, "%m-%d %H:%M:%S", localtime(&now));
    printf("%s ", t);
}

static int last = -1;   // 0 off, 1 red, 2 green

static void set_green(int on) {
    char cmd[32];
    snprintf(cmd, sizeof cmd, "out %d %d", GREEN_PIN, on);
    writef(PINS, cmd);
}

static void update(const char *why) {
    char st[32] = "", cap[16] = "0", plug[16] = "";
    readf(BAT "/status", st, sizeof st);
    readf(BAT "/capacity", cap, sizeof cap);
    int c = 0; sscanf(cap, "%d", &c);
    int plugged;
    if (readf(PLUG, plug, sizeof plug) > 0) plugged = strcmp(plug, "0") != 0;
    else plugged = !strcmp(st, "Charging") || !strcmp(st, "Full");
    // At 100% the charger keeps topping up and status flips Full -> Charging again,
    // so "Charging" at 100% counts as full.
    // Once green, stay green on the charger until it really drains (top-up cycles dip to 99%
    // and would flip red/green over and over).
    int full = c >= 100 || !strcmp(st, "Full") || (last == 2 && plugged && c >= FULL_HOLD);
    int want = !plugged ? 0 : full ? 2 : 1;
    if (want == 2 && access(PINS, W_OK) != 0) want = 0;   // no green control: off when full
    if (want != last) {
        if (want != 2) set_green(0);
        writef(LIGHTS, want == 1 ? "0.1" : "0.0");
        if (want == 2) set_green(1);
        static const char *name[] = { "off", "RED", "GREEN" };
        stamp(); printf("%s (%s %d%%, plug %s, %s)\n", name[want], st, c, plug[0] ? plug : "?", why);
        fflush(stdout);
        last = want;
    }
}

int main(void) {
    setenv("TZ", "MST7MDT,M3.2.0,M11.1.0", 1);  // static binary: Android has no zoneinfo for us; log in Mountain time
    tzset();
    setvbuf(stdout, NULL, _IOLBF, 0);
    int s = socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC, NETLINK_KOBJECT_UEVENT);
    struct sockaddr_nl a = { .nl_family = AF_NETLINK, .nl_pid = 0, .nl_groups = 1 };
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) < 0) {
        perror("chargeled: uevent socket"); return 1;
    }
    stamp(); printf("chargeled: listening for power_supply uevents\n");
    update("start");
    char buf[8192];
    for (;;) {
        struct pollfd p = { s, POLLIN, 0 };
        int r = poll(&p, 1, 60000);
        if (r < 0) { if (errno == EINTR) continue; perror("poll"); return 1; }
        if (r == 0) { update("timer"); continue; }
        int n = recv(s, buf, sizeof buf - 1, 0);
        if (n <= 0) continue;
        buf[n] = 0;
        int ps = 0;  // uevent = "action@path\0KEY=VAL\0..."
        for (char *k = buf; k < buf + n; k += strlen(k) + 1)
            if (!strcmp(k, "SUBSYSTEM=power_supply")) ps = 1;
        if (!ps) continue;
        writef("/sys/power/wake_lock", "chargeled");
        update("uevent");
        writef("/sys/power/wake_unlock", "chargeled");
    }
}
