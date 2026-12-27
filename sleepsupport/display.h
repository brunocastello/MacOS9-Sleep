/* see display.c */
#include "../video/partner.h"
typedef struct {
    long handlers, handlerError;            /* display handlers that ours stands in front of */
    UInt32 sleeps, wakes, lost, configWritten, config[16];
    Boolean waiting;                        /* the card was not started again */
} DisplayReport;
Boolean DisplayUse(const SleepPartner *partner);    /* false: not a chip we can start again */
Boolean DisplayUseSecond(const SleepPartner *partner);      /* another output of the same chip */
void DisplayPrepare(void);                          /* before any device is asked or put to sleep */
void DisplayGetReport(DisplayReport *report);
