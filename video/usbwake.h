/* see usbwake.c */
#include <MacTypes.h>
typedef struct {
    long handlers, controllers;             /* power handlers in all; USB controllers among them */
    long clockCleared, clockWasClear;       /* Apple's own controller: its clock is no longer stopped in sleep */
    long wrapped;                           /* NEC controllers whose settings are kept over a sleep */
    UInt32 lost, restored;                  /* since startup: controllers that forgot everything, and were set up again */
    struct { char type[16]; UInt32 id, flags, priority; } entry[32];
} UsbWakeReport;
/* Finds the USB controllers' power handlers. apply: also makes them ready for a sleep; harmless to repeat. */
void UsbWakePrepare(Boolean apply, UsbWakeReport *report);
