#ifndef QNX_SHIM_NEUTRINO_H
#define QNX_SHIM_NEUTRINO_H
#include "../qnx_common.h"
#include <signal.h>

#define _NTO_TCTL_IO            14
#define _NTO_CHF_PRIVATE        0x0400
#define _NTO_SIDE_CHANNEL       0x40000000
#define _NTO_INTR_FLAGS_TRK_MSK 0x0004
#define _PULSE_CODE_MINAVAIL    0

struct _pulse {
    uint16_t type;
    uint16_t subtype;
    int8_t   code;
    uint8_t  zero[3];
    union sigval value;
    int32_t  scoid;
};

int  ThreadCtl(int cmd, void *data);
int  ChannelCreate(unsigned flags);
int  ChannelDestroy(int chid);
int  ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags);
int  ConnectDetach(int coid);
int  MsgReceivePulse(int chid, void *pulse, size_t bytes, void *info);
int  MsgSendPulse(int coid, int priority, int code, int value);
int  MsgReply(rcvid_t rcvid, long status, const void *msg, size_t bytes);
int  MsgRegisterEvent(struct sigevent *event, int coid);
int  InterruptAttachEvent(int intr, const struct sigevent *event, unsigned flags);
int  InterruptDetach(int id);
int  InterruptUnmask(int intr, int id);
uint64_t ClockCycles(void);

void SIGEV_PULSE_INIT(struct sigevent *e, int coid, int prio, int code, int value);
void SIGEV_MAKE_UPDATEABLE(struct sigevent *e);
#endif
