/*
 * PID 1 of the second end-to-end guest: Tactile's own virtio-mmio transport
 * (src/virtio_mmio.c) and virtqueue (src/virtq.c) driving QEMU's real
 * virtio-multitouch device, with no kernel driver in between.
 *
 * QEMU's "microvm" machine puts virtio-mmio devices at fixed addresses. The
 * kernel is told nothing about them, so this program owns the device: it
 * maps the registers through /dev/mem, gives the device one locked page for
 * the queue (its physical address comes from /proc/self/pagemap), and polls.
 * Those two things are the Linux side of src/osdep.h; on QNX they are
 * mmap_device_memory() and mmap(MAP_PHYS). Everything else is the code the
 * QNX driver runs.
 *
 * Frames are printed in the same format as guest_init.c, and
 * tests/e2e/run.py checks them against the gestures it sent.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <unistd.h>

#include "../../src/log.h"
#include "../../src/osdep.h"
#include "../../src/vinput.h"
#include "../../src/virtio_pci.h"

#define MICROVM_MMIO_BASE  0xfeb00000ull    /* QEMU hw/i386/microvm: 512 bytes per slot */
#define MICROVM_MMIO_SLOTS 24
#define PAGE 4096ul

static int devmem = -1;

static void die(const char *what)
{
    printf("TACTILE-FAIL %s\n", what);
    fflush(stdout);
    reboot(RB_POWER_OFF);
    _exit(1);
}

void tactile_log(int severity, const char *fmt, ...)
{
    va_list ap;

    (void)severity;
    printf("log: ");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

void *tactile_map_device(uint64_t phys, size_t len)
{
    uint64_t base = phys & ~(uint64_t)(PAGE - 1);
    size_t off = (size_t)(phys - base);
    void *p = mmap(NULL, off + len, PROT_READ | PROT_WRITE, MAP_SHARED, devmem, (off_t)base);

    return p == MAP_FAILED ? NULL : (uint8_t *)p + off;
}

void tactile_unmap_device(void *p, size_t len)
{
    size_t off = (uintptr_t)p & (PAGE - 1);

    munmap((uint8_t *)p - off, off + len);
}

void *tactile_dma_alloc(size_t len, uint64_t *phys)
{
    uint64_t entry = 0;
    void *p;
    int fd;

    if (len > PAGE)
        return NULL;        /* one page is contiguous by definition; the queue fits */
    p = mmap(NULL, PAGE, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS | MAP_LOCKED | MAP_POPULATE, -1, 0);
    if (p == MAP_FAILED)
        return NULL;
    memset(p, 0, PAGE);
    fd = open("/proc/self/pagemap", O_RDONLY);
    if (fd < 0 || pread(fd, &entry, sizeof(entry), (off_t)((uintptr_t)p / PAGE * 8)) != sizeof(entry) ||
        !(entry >> 63)) {
        munmap(p, PAGE);
        return NULL;
    }
    close(fd);
    *phys = (entry & ((1ull << 55) - 1)) * PAGE;
    return p;
}

void tactile_dma_free(void *p, size_t len)
{
    (void)len;
    munmap(p, PAGE);
}

/* The slot that holds a virtio-input device (device id 18), or 0. */
static uint64_t find_input(void)
{
    for (unsigned i = 0; i < MICROVM_MMIO_SLOTS; i++) {
        uint64_t addr = MICROVM_MMIO_BASE + i * 0x200ull;
        volatile uint32_t *r = tactile_map_device(addr, 16);
        int hit = r && r[0] == 0x74726976u && r[2] == VIRTIO_ID_INPUT;

        if (r)
            tactile_unmap_device((void *)r, 16);
        if (hit)
            return addr;
    }
    return 0;
}

static void bring_up(struct vpci *d, struct virtq *q, uint64_t addr)
{
    if (vmmio_open(d, addr, -1, VIRTIO_ID_INPUT) != 0)
        die("vmmio_open");
    if (vmmio_init_device(d) != 0)
        die("vmmio_init_device");
    if (vmmio_setup_queue(d, 0, q, 64, sizeof(struct virtio_input_event)) != 0)
        die("vmmio_setup_queue");
    vmmio_driver_ok(d);
    vmmio_notify(d, 0);
}

int main(void)
{
    struct vpci d;
    struct virtq q;
    struct vi_parser p;
    struct virtio_input_absinfo slots = { 0 }, xs = { 0 };
    char name[64] = "";
    uint64_t addr;

    mount("devtmpfs", "/dev", "devtmpfs", 0, NULL);
    mount("proc", "/proc", "proc", 0, NULL);
    setvbuf(stdout, NULL, _IOLBF, 0);
    if ((devmem = open("/dev/mem", O_RDWR | O_SYNC)) < 0)
        die("open /dev/mem");
    if (!(addr = find_input()))
        die("no virtio-mmio input device found");

    /* up, down, and up again: close and re-open must leave a working device */
    bring_up(&d, &q, addr);
    vmmio_close(&d);
    bring_up(&d, &q, addr);
    if (vmmio_status(&d) != 15)     /* ACKNOWLEDGE | DRIVER | DRIVER_OK | FEATURES_OK */
        die("device status after DRIVER_OK");

    vi_cfg_read(d.device, VIRTIO_INPUT_CFG_ID_NAME, 0, name, sizeof(name) - 1);
    if (!vi_cfg_read(d.device, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_SLOT, &slots, sizeof(slots)) ||
        !vi_cfg_read(d.device, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_POSITION_X, &xs, sizeof(xs)))
        die("device config has no multitouch axes");
    vi_parser_init(&p, slots.max + 1);
    printf("TACTILE-READY name='%s' slots=%u xmax=%u queue=%u transport=virtio-mmio@0x%llx\n",
           name, slots.max + 1, xs.max, q.size, (unsigned long long)addr);

    for (;;) {
        uint16_t id;
        const void *buf;
        uint32_t len;
        unsigned got = 0;

        while (virtq_pop(&q, &id, &buf, &len)) {
            struct virtio_input_event ev;

            memcpy(&ev, buf, sizeof(ev));
            virtq_push(&q, id);
            got++;
            if (!vi_parser_feed(&p, &ev))
                continue;
            printf("FRAME %u down=%u", p.frames, p.frame.down_count);
            for (unsigned i = 0; i < p.frame.nslots; i++)
                if (p.frame.c[i].down)
                    printf(" %u:%d,%d", i, p.frame.c[i].x, p.frame.c[i].y);
            printf("\n");
        }
        if (got) {
            vmmio_notify(&d, 0);    /* buffers are back on the ring */
            vmmio_read_isr(&d);     /* acknowledge the interrupt we did not wait for */
        } else {
            usleep(500);
        }
    }
}
