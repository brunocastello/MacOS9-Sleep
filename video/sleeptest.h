/* What WakeTest asks of the driver. */
#include "radeonwake.h"
#include "usbwake.h"
#define kSleepCycleCode  201    /* Control: the display through its sleep and wake at once, the Mac awake */
#define kSleepReportCode 202    /* Status: what the power code found; it changes nothing */
#define kDifferences 40
typedef struct {
    UInt32 restart;             /* in: start the chip from nothing, as after a loss of power */
    UInt32 woke, pictureKept;   /* out */
    UInt32 configRead, configWritten;
    long different;             /* registers that came back with another value */
    RadeonDifference first[kDifferences];
} SleepCycle;
typedef struct {
    long handlerError;          /* of AddDevicePowerHandler */
    long tableCount;            /* words of ATY,MRT */
    UInt32 table[8], config[16], sleeps, wakes, lost;
    UInt32 frames, interrupts, timerError, revived, offAtWake;  /* the cursor's timer */
    UsbWakeReport usb;
    long behind;                /* display handlers that ours stands in front of */
    struct { UInt32 proc, code, refCon, ours, words[8]; } other[4];
} SleepReport;
