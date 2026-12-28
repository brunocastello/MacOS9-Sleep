/* What the extension "Sleep Support" tells about itself: Gestalt 'SlpS' gives the address of this block. */
#include <MacTypes.h>
#include "usbwake.h"
#include "display.h"
#define kSupportSelector 'SlpS'
#define kSupportMagic    'SlS6'
enum {                                      /* state: how far it came. Below kSupportReady nothing was changed */
    kSupportStarted, kSupportUnknownMac, kSupportNoPowerManager, kSupportNoPowerPlugin, kSupportOtherPowerPlugin,
    kSupportDoneByROM, kSupportNoDisplayDriver, kSupportOtherSecondDisplay, kSupportNoCpuHook, kSupportNoSleepQueue, kSupportOldDisplayDriver,
    kSupportReady = 100
};
typedef struct {
    UInt32 magic;
    long state;
    char model[32];
    UInt32 plugin, pluginCode;              /* via-pmu-99: its data and its code */
    long words;                             /* changed in it */
    long genericDrivers, genericOpen, ourDrivers;       /* screen drivers found */
    UInt32 holdBefore, holdAfter;           /* reasons not to sleep, counted by the Power Manager */
    long ethernet;                          /* copies of the driver that were changed */
    UInt32 ethernetAt[4];                   /* the first of them */
    UInt32 requests, demands, wakes;        /* seen in the sleep queue */
    UInt32 here, zoneFrom, zoneTo;          /* this block, and the system heap */
    long lid;                               /* 1: nothing but the lid wakes it when that is closed; < 0: not in place */
    UInt32 lidClosed;                       /* when it last went to sleep */
    UInt32 sleptOn, sleptOnAll;             /* woken under a closed lid and sent back: in the last sleep, since startup */
    UInt32 quiet;                           /* USB could not wake it at the end of the last sleep */
    UInt32 wakeCause, lidAtWake;            /* at the last wake: the PMU's bits (4: power adapter), was the lid called closed */
    void (*usb)(Boolean apply, UsbWakeReport *report);
    void (*display)(DisplayReport *report);
} SupportStatus;
