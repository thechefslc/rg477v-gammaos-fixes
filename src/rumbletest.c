// rumbletest: play one rumble effect on an input device, like a game would.
// Usage: rumbletest /dev/input/eventN [ms] [strength 0-65535]
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s /dev/input/eventN [ms] [strength]\n", argv[0]); return 2; }
    int ms = argc > 2 ? atoi(argv[2]) : 500;
    int strength = argc > 3 ? atoi(argv[3]) : 0xc000;
    int fd = open(argv[1], O_RDWR);
    if (fd < 0) { perror("open"); return 1; }
    char name[128] = ""; ioctl(fd, EVIOCGNAME(sizeof name), name);
    struct ff_effect e; memset(&e, 0, sizeof e);
    e.type = FF_RUMBLE; e.id = -1;
    e.u.rumble.strong_magnitude = strength; e.u.rumble.weak_magnitude = strength / 2;
    e.replay.length = ms;
    if (ioctl(fd, EVIOCSFF, &e) < 0) { perror("EVIOCSFF upload"); return 1; }
    struct input_event ev; memset(&ev, 0, sizeof ev);
    ev.type = EV_FF; ev.code = e.id; ev.value = 1;
    if (write(fd, &ev, sizeof ev) != sizeof ev) { perror("play"); return 1; }
    printf("'%s': rumble id=%d %d ms strength %#x\n", name, e.id, ms, strength);
    usleep((ms + 200) * 1000);
    ioctl(fd, EVIOCRMFF, e.id);
    close(fd);
    return 0;
}
