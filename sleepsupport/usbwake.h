/* see usbwake.c */
#include <MacTypes.h>
typedef struct {                            /* the last sleep: what was armed, and who asked for the wake */
    long cpuHook;                           /* 1, 2, 3 found (in the system heap, elsewhere, where we were told), -1 not found, 0 not looked for */
    UInt32 fcr3Before, fcr3After, ownControl, ownStatus, ownBefore[2], ownAfter[2];
    struct { UInt32 power, status, before[4], after[4]; } nec[4];
} UsbWakeSeen;
typedef struct {
    long handlers, controllers;             /* power handlers in all; USB controllers among them */
    long clockCleared, clockWasClear;       /* Apple's own controller: its clock is no longer stopped in sleep */
    long wrapped;                           /* NEC controllers whose settings are kept over a sleep */
    UInt32 lost, restored;                  /* since startup: controllers that forgot everything, and were set up again */
    struct { char type[16]; UInt32 id, flags, priority; } entry[32];
    UsbWakeSeen seen;
} UsbWakeReport;
/* Finds the USB controllers' power handlers. apply: also makes them ready for a sleep; harmless to repeat. */
/* At startup, with the address of via-pmu-99's data: only the hook around the CPU's sleep (> 0: it is in place). The
 * controllers wait for the first sleep: until then the system may still replace their handlers. */
long UsbWakePlugin(UInt32 data);
void UsbWakePrepare(Boolean apply, UsbWakeReport *report);
void UsbWakeBegin(Boolean (*lidClosed)(void));      /* a sleep begins; if the lid is closed, USB may not end it */
Boolean UsbWakeIsQuiet(void);
Boolean UsbWakeAsked(void);                 /* did USB end the sleep? */
void UsbWakeSilence(void);                  /* not again in this sleep */
