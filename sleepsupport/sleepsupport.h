/* What the extension "Sleep Support" tells about itself: Gestalt 'SlpS' gives the address of this block. */
#include <MacTypes.h>
#include "usbwake.h"
#define kSupportSelector 'SlpS'
#define kSupportMagic    'SlS2'
enum {                                      /* state: how far it came. Below kSupportReady nothing was changed */
    kSupportStarted, kSupportUnknownMac, kSupportNoPowerManager, kSupportNoPowerPlugin, kSupportOtherPowerPlugin,
    kSupportDoneByROM, kSupportNoDisplayDriver, kSupportOtherSecondDisplay, kSupportNoCpuHook, kSupportNoSleepQueue,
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
    long ethernet;                          /* 1 changed, 2 was so already, 0 not found, or an error */
    UInt32 ethernetAt;                      /* the driver, in the Name Registry */
    UInt32 requests, demands, wakes;        /* seen in the sleep queue */
    UInt32 here, zoneFrom, zoneTo;          /* this block, and the system heap */
    void (*usb)(Boolean apply, UsbWakeReport *report);
} SupportStatus;
