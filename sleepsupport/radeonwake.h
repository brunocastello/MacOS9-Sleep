/* SPDX-License-Identifier: GPL-2.0 -- see radeonwake.c */
#include <MacTypes.h>
typedef struct { UInt32 where, was, now; } RadeonDifference;
void RadeonSleep(volatile UInt8 *regs);         /* saves the chip and turns the panel off */
Boolean RadeonLostPower(void);
/* lost: start the chip from nothing (the memory's contents are gone). The panel comes back without its light. */
Boolean RadeonWake(volatile UInt8 *memory, const UInt32 *table, int count, Boolean lost);
UInt32 RadeonLight(void);                       /* LVDS_GEN_CNTL as it was: the picture's owner writes it, once the picture is back */
int RadeonCompare(RadeonDifference *to, int room);
