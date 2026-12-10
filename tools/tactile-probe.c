/*
 * tactile-probe: talk to a virtio-input device directly, without mtouch.
 * Prints the device config, then every event and every finished frame.
 * Use it to bring up a new VM before starting the driver.
 *
 *   tactile-probe [-d index] [-n frames] [-p]     (-p: poll, ignore the IRQ)
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/neutrino.h>

#include "../src/vinput.h"
#include "../src/virtio_pci.h"
#include "../src/virtq.h"

static const char *code_name(uint16_t type, uint16_t code)
{
    if (type == EV_SYN) return "SYN_REPORT";
    if (type == EV_KEY && code == BTN_TOUCH) return "BTN_TOUCH";
    switch (code) {
    case ABS_MT_SLOT:        return "ABS_MT_SLOT";
    case ABS_MT_TRACKING_ID: return "ABS_MT_TRACKING_ID";
    case ABS_MT_POSITION_X:  return "ABS_MT_POSITION_X";
    case ABS_MT_POSITION_Y:  return "ABS_MT_POSITION_Y";
    case ABS_MT_PRESSURE:    return "ABS_MT_PRESSURE";
    case ABS_MT_TOUCH_MAJOR: return "ABS_MT_TOUCH_MAJOR";
    case ABS_MT_TOUCH_MINOR: return "ABS_MT_TOUCH_MINOR";
    case ABS_MT_ORIENTATION: return "ABS_MT_ORIENTATION";
    }
    return "?";
}

static void show_abs(struct vpci *d, uint8_t code, const char *name)
{
    struct virtio_input_absinfo a;
    if (vpci_input_cfg(d, VIRTIO_INPUT_CFG_ABS_INFO, code, &a, sizeof(a)))
        printf("  %-20s min %u max %u\n", name, a.min, a.max);
}

int main(int argc, char **argv)
{
    struct vpci d;
    struct virtq q;
    struct vi_parser p;
    struct virtio_input_absinfo slots = { .max = 0 };
    char name[64] = { 0 };
    unsigned index = 0, poll = 0;
    uint64_t mmio = 0;
    int mmio_irq = -1;
    unsigned long limit = 0;
    int opt, chid, coid, iid = -1;
    struct sigevent ev;
    struct _pulse pulse;

    while ((opt = getopt(argc, argv, "d:n:pm:i:")) != -1) {
        switch (opt) {
        case 'd': index = strtoul(optarg, NULL, 0); break;
        case 'n': limit = strtoul(optarg, NULL, 0); break;
        case 'p': poll = 1; break;
        case 'm': mmio = strtoull(optarg, NULL, 0); break;
        case 'i': mmio_irq = (int)strtol(optarg, NULL, 0); break;
        default:
            fprintf(stderr, "usage: %s [-d index | -m mmio-address [-i irq]] [-n frames] [-p]\n", argv[0]);
            return 2;
        }
    }
    if (ThreadCtl(_NTO_TCTL_IO, 0) == -1) {
        perror("ThreadCtl(_NTO_TCTL_IO) (run as root)");
        return 1;
    }
    if (mmio) {
        if (vmmio_open(&d, mmio, mmio_irq, VIRTIO_ID_INPUT) != 0) {
            fprintf(stderr, "no virtio-mmio input device at 0x%llx\n", (unsigned long long)mmio);
            return 1;
        }
    } else if (vpci_open(&d, index, VIRTIO_PCI_DID_INPUT) != 0) {
        fprintf(stderr, "no virtio-input device #%u (QEMU: -device virtio-multitouch-pci)\n", index);
        return 1;
    }
    if (vpci_init_device(&d) != 0)
        return 1;

    vpci_input_cfg(&d, VIRTIO_INPUT_CFG_ID_NAME, 0, name, sizeof(name) - 1);
    vpci_input_cfg(&d, VIRTIO_INPUT_CFG_ABS_INFO, ABS_MT_SLOT, &slots, sizeof(slots));
    printf("device  %s\nirq     %d\n", name, d.irq);
    show_abs(&d, ABS_MT_SLOT, "ABS_MT_SLOT");
    show_abs(&d, ABS_MT_TRACKING_ID, "ABS_MT_TRACKING_ID");
    show_abs(&d, ABS_MT_POSITION_X, "ABS_MT_POSITION_X");
    show_abs(&d, ABS_MT_POSITION_Y, "ABS_MT_POSITION_Y");
    /* optional axes: printed only when the device has them */
    show_abs(&d, ABS_MT_PRESSURE, "ABS_MT_PRESSURE");
    show_abs(&d, ABS_MT_TOUCH_MAJOR, "ABS_MT_TOUCH_MAJOR");
    show_abs(&d, ABS_MT_TOUCH_MINOR, "ABS_MT_TOUCH_MINOR");
    show_abs(&d, ABS_MT_ORIENTATION, "ABS_MT_ORIENTATION");

    if (vpci_setup_queue(&d, 0, &q, 64, sizeof(struct virtio_input_event)) != 0) {
        fprintf(stderr, "queue setup failed\n");
        return 1;
    }
    vpci_driver_ok(&d);
    vpci_notify(&d, 0);
    vi_parser_init(&p, slots.max + 1);   /* slots are 0..max inclusive */
    printf("queue   %u buffers; touch the QEMU window (Ctrl-C to stop)\n", q.size);
    fflush(stdout);

    chid = ChannelCreate(_NTO_CHF_PRIVATE);
    coid = ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (!poll && d.irq >= 0) {
        SIGEV_PULSE_INIT(&ev, coid, 21, _PULSE_CODE_MINAVAIL, 0);
        SIGEV_MAKE_UPDATEABLE(&ev);
        MsgRegisterEvent(&ev, coid);
        iid = InterruptAttachEvent(d.irq, &ev, _NTO_INTR_FLAGS_TRK_MSK);
    }
    printf("mode    %s\n", iid == -1 ? "polling every 2 ms" : "interrupt pulse");

    for (;;) {
        uint16_t id;
        const void *buf;
        uint32_t len;
        unsigned got = 0;

        if (iid != -1) {
            MsgReceivePulse(chid, &pulse, sizeof(pulse), NULL);
            vpci_read_isr(&d);
        } else {
            struct timespec ts = { 0, 2000000 };
            nanosleep(&ts, NULL);
        }
        while (virtq_pop(&q, &id, &buf, &len)) {
            struct virtio_input_event e;
            memcpy(&e, buf, sizeof(e));
            virtq_push(&q, id);
            got++;
            printf("  %-18s %d\n", code_name(e.type, e.code), (int32_t)e.value);
            if (vi_parser_feed(&p, &e)) {
                printf("frame %u: %u down", p.frames, p.frame.down_count);
                for (unsigned i = 0; i < p.frame.nslots; i++)
                    if (p.frame.c[i].down)
                        printf("  [slot %u id %u %d,%d]", i, p.frame.c[i].id,
                               p.frame.c[i].x, p.frame.c[i].y);
                printf("\n");
                if (limit && p.frames >= limit)
                    goto done;
            }
        }
        if (got)
            vpci_notify(&d, 0);
        if (iid != -1)
            InterruptUnmask(d.irq, iid);
        fflush(stdout);
    }
done:
    if (iid != -1)
        InterruptDetach(iid);
    vpci_close(&d);
    printf("probe: %u events, %u frames, %u ignored\n", p.events, p.frames, p.ignored);
    return 0;
}
