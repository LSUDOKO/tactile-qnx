/*
 * PID 1 of the end-to-end test guest (a stock Linux kernel booted by QEMU).
 *
 * It loads virtio_input, finds the multitouch event device, and feeds every
 * evdev event through Tactile's own parser (src/vinput.c), the same code the
 * QNX driver runs. Each finished frame is printed on the serial console, and
 * tests/e2e/run.py checks those frames against the gestures it sent.
 *
 * The guest is a test fixture only: it checks QEMU's real event stream and
 * our parser together. The QNX transport is checked on QNX.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "../../src/vinput.h"

#define BIT(a, n) ((a)[(n) / 8] & (1 << ((n) % 8)))

static void die(const char *what)
{
    printf("TACTILE-FAIL %s\n", what);
    fflush(stdout);
    reboot(RB_POWER_OFF);
    _exit(1);
}

static int find_touch(int *nslots, char *name, size_t namelen)
{
    for (int tries = 0; tries < 100; tries++) {
        for (int i = 0; i < 16; i++) {
            char path[32];
            unsigned char abs[ABS_CNT / 8 + 1] = { 0 };
            struct input_absinfo slot;
            int fd;

            snprintf(path, sizeof(path), "/dev/input/event%d", i);
            if ((fd = open(path, O_RDONLY)) < 0)
                continue;
            if (ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs) >= 0 && BIT(abs, ABS_MT_SLOT) &&
                ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slot) >= 0) {
                *nslots = slot.maximum + 1;
                ioctl(fd, EVIOCGNAME(namelen), name);
                return fd;
            }
            close(fd);
        }
        usleep(50000);
    }
    return -1;
}

int main(void)
{
    struct vi_parser p;
    struct input_event ie;
    char name[64] = "";
    int fd, mod, nslots = 0;

    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);

    /* no module file: the kernel has virtio_input built in */
    if ((mod = open("/virtio_input.ko", O_RDONLY)) >= 0 &&
        syscall(SYS_finit_module, mod, "", 0) != 0)
        die("loading virtio_input.ko");
    if ((fd = find_touch(&nslots, name, sizeof(name))) < 0)
        die("no multitouch event device");

    vi_parser_init(&p, (unsigned)nslots);
    printf("TACTILE-READY name='%s' slots=%d\n", name, nslots);

    while (read(fd, &ie, sizeof(ie)) == sizeof(ie)) {
        struct virtio_input_event ev = { ie.type, ie.code, (uint32_t)ie.value };

        if (!vi_parser_feed(&p, &ev))
            continue;
        printf("FRAME %u down=%u", p.frames, p.frame.down_count);
        for (unsigned i = 0; i < p.frame.nslots; i++)
            if (p.frame.c[i].down)
                printf(" %u:%d,%d", i, p.frame.c[i].x, p.frame.c[i].y);
        printf("\n");
    }
    die("event read failed");
}
