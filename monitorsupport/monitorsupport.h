/* What the extension "Monitor Support" tells about itself: Gestalt 'MonS' gives the address of this block. */
#include <MacTypes.h>
#define kMonitorSelector 'MonS'
#define kMonitorMagic    'MoS2'
enum {                                      /* state: how far it came. Below kMonitorReplacing nothing was changed */
    kMonitorStarted, kMonitorUnknownMac, kMonitorNoLibrary, kMonitorNoPanel, kMonitorDoneByROM, kMonitorOtherDriver, kMonitorNoScreen,
    kMonitorNoRoom, kMonitorBadFragment,
    kMonitorReplacing = 50, kMonitorReplaceFailed,
    kMonitorReady = 100
};
typedef struct { long error; UInt32 mode, id, base, page; } ScreenMode;
typedef struct {
    UInt32 magic;
    long state, error;
    long ref;                               /* the panel's driver */
    long generic;                           /* generic screen drivers found; the other one is the second output */
    UInt32 gdBase, gdRow, gdDepth, gdMode;  /* the screen as QuickDraw had it */
    ScreenMode before, after;
    long gamma;                             /* 1: handed over from the old driver */
    UInt32 holdBefore, holdReplaced, holdAfter;     /* reasons not to sleep, counted by the Power Manager */
    long light;                             /* 0 no light driver, 1 it looks for our screen now, 2 it did already, -1 unknown version */
    long moved;                             /* the picture was somewhere else afterwards */
    long second;                            /* the second output: 0 not found, 1 a monitor is there, 2 none: screen taken away, -1 that failed */
    long secondRef, removeError, disableError, screensBefore, screensAfter;
} MonitorStatus;
