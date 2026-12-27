/* display.c: turns the graphics card off after everything that uses the display has gone to sleep, and starts it again
 * before anything uses it. The chip itself is radeonwake.c's business (GPL-2.0), the picture the screen driver's.
 * Moved here from the screen driver (video/snowy.c), where it was proven on the iBook G4.
 * Written with the help of Claude (Anthropic). */
#include <DriverServices.h>
#include <PCI.h>
#include <Power.h>
#include "display.h"
#include "radeonwake.h"

typedef OSStatus (*PowerProc)(UInt32 message, void *param, UInt32 refCon, RegEntryID *node);
#define Low(a) (*(volatile UInt32 *)(a))
#define kPowerGlobals 0xD18UL
#define kMaxHandlers 4

static SleepPartner gPartner, gSecond;       /* the panel's driver; the external monitor's, if there is one (magic 0: none) */
static struct { UInt32 entry; PowerProc original; Boolean slept; } gBehind[kMaxHandlers];
static int gBehindCount;
static struct {
    volatile Boolean asleep;                /* the card may be without power */
    Boolean configSaved, added;
    UInt32 config[16], sleeps, wakes, lost, configWritten;
    long handlerError;
} g;

static Boolean Sane(UInt32 a) { return a >= 0x3000 && a < 0x80000000UL && !(a & 3); }
static Boolean SaneCode(UInt32 a) { return Sane(a) || (a >= 0xFFC00000UL && !(a & 3)); }

static void GoToSleep(void)
{
    long i;
    if (g.asleep) return;
    g.asleep = true;
    g.sleeps++;
    gPartner.leave();
    if (gSecond.magic) gSecond.leave();
    g.configSaved = true;
    for (i = 0; i < 16; i++)
        if (ExpMgrConfigReadLong(gPartner.card, (LogicalAddress)(i * 4), &g.config[i]) != noErr) g.configSaved = false;
    RadeonSleep(gPartner.regs);
}

/* The PCI settings first: until they are back the card does not answer, and touching it would hang the Mac.
 * On any doubt the card is left alone: the screen stays dark, the Mac goes on. */
static Boolean ConfigBack(void)
{
    static const UInt8 order[] = { 3, 4, 5, 6, 7, 8, 9, 12, 13, 15, 1 };
    UInt32 v = 0;
    int k;
    g.configWritten = 0;
    if (!g.configSaved || ExpMgrConfigReadLong(gPartner.card, (LogicalAddress)0, &v) != noErr || v != g.config[0]) return false;
    for (k = 0; k < (int)sizeof(order); k++) {
        int i = order[k];
        UInt32 mask = i == 1 || i == 3 ? 0xFFFF : 0xFFFFFFFF;       /* not the status bits, not the self-test */
        if (ExpMgrConfigReadLong(gPartner.card, (LogicalAddress)(i * 4), &v) != noErr) return false;
        if ((v & mask) == (g.config[i] & mask)) continue;
        if (ExpMgrConfigWriteLong(gPartner.card, (LogicalAddress)(i * 4), g.config[i] & mask) != noErr) return false;
        g.configWritten++;
    }
    if (ExpMgrConfigReadLong(gPartner.card, (LogicalAddress)4, &v) != noErr || !(v & 2)) return false;
    for (k = 4; k <= 6; k++)
        if (ExpMgrConfigReadLong(gPartner.card, (LogicalAddress)(k * 4), &v) != noErr || v != g.config[k]) return false;
    return true;
}

static void WakeUp(void)
{
    Boolean lost;
    if (!g.asleep || !ConfigBack()) return;
    lost = RadeonLostPower();
    if (lost) g.lost++;
    if (!RadeonWake(gPartner.memory, gPartner.table, (int)gPartner.tableCount, lost)) return;
    if (gSecond.magic) gSecond.back(lost, 0);
    gPartner.back(lost, RadeonLight());
    g.asleep = false;
    g.wakes++;
}

static OSStatus Power(UInt32 message, void *param, UInt32 refCon, RegEntryID *node)
{
    PowerProc original = 0;
    OSStatus err = noErr;
    int i, me = -1;
    for (i = 0; i < gBehindCount; i++) if (gBehind[i].entry == (UInt32)node - 0x14) me = i;
    if (me >= 0) original = gBehind[me].original;
    switch (message) {
    case kSleepDemand:
        if (original) err = original(message, param, refCon, node);
        if (me >= 0) gBehind[me].slept = true;
        for (i = 0; i < gBehindCount && gBehind[i].slept; i++) {}
        if (i == gBehindCount) GoToSleep();
        return err;
    case kSleepWakeUp:
        for (i = 0; i < gBehindCount; i++) gBehind[i].slept = false;
        WakeUp();
        err = original ? original(message, param, refCon, node) : noErr;
        if (!g.asleep) { gPartner.settled(); if (gSecond.magic) gSecond.settled(); }
        return err;
    case kSleepRequest:
    case kSleepRevoke:
        return original ? original(message, param, refCon, node) : noErr;
    default:
        return original ? original(message, param, refCon, node) : kPowerMgtMessageNotHandled;
    }
}

/* Something in the system adds a "display" handler for each display, and the Power Manager takes one per node (-13006). So
 * ours stands in front of those: the card goes off after the last of them has gone to sleep and is back before the first of
 * them wakes; either could touch it. Harmless to repeat. */
static void Adopt(void)
{
    UInt32 globals = Low(kPowerGlobals), e;
    int n, k;
    if (!Sane(globals)) return;
    for (e = Low(globals + 0x308), n = 0; Sane(e) && n < 64; e = Low(e), n++) {
        const char *type = (const char *)(e + 0x28), *want = "display";
        UInt32 proc = Low(e + 4);
        for (k = 0; k < 8 && type[k] == want[k]; k++) {}
        if (k < 8 || proc == (UInt32)Power || (Low(e + 8) & 1) || !SaneCode(proc) || !SaneCode(Low(proc))) continue;
        for (k = 0; k < gBehindCount && gBehind[k].entry != e; k++) {}      /* the same entry with a new handler: take that one */
        if (k == kMaxHandlers) break;
        gBehind[k].entry = e;
        gBehind[k].original = (PowerProc)proc;
        gBehind[k].slept = false;
        if (k == gBehindCount) gBehindCount++;
        Low(e + 4) = (UInt32)Power;
    }
}

Boolean DisplayUse(const SleepPartner *partner)
{
    if (partner->magic != kPartnerMagic || partner->chip != kChipRV350 || !partner->regs || !partner->memory ||
        !partner->table || partner->tableCount < 2) return false;
    gPartner = *partner;
    return true;
}
Boolean DisplayUseSecond(const SleepPartner *partner)
{
    if (partner->magic != kPartnerMagic || partner->chip != kChipRV350 || partner->regs != gPartner.regs) return false;
    gSecond = *partner;
    return true;
}

void DisplayPrepare(void)
{
    int i;
    if (!gPartner.magic || g.asleep) return;
    Adopt();
    if (gBehindCount == 0 && !g.added) {
        g.handlerError = AddDevicePowerHandler(gPartner.display, Power, 0, "display");
        g.added = g.handlerError == noErr;
    }
    for (i = 0; i < gBehindCount; i++) gBehind[i].slept = false;
    gPartner.ready();
    if (gSecond.magic) gSecond.ready();
}

void DisplayGetReport(DisplayReport *r)
{
    int i;
    r->handlers = gBehindCount;
    r->handlerError = g.handlerError;
    r->sleeps = g.sleeps;
    r->wakes = g.wakes;
    r->lost = g.lost;
    r->configWritten = g.configWritten;
    for (i = 0; i < 16; i++) r->config[i] = g.config[i];
    r->waiting = g.asleep;
}
