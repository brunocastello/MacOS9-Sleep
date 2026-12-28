/* SPDX-License-Identifier: ISC
 *
 * usbwake.c: what Mac OS 9's USB needs to live through a real sleep on an Intrepid Mac with a NEC USB controller.
 *
 * From mini-9 (src/ndrv/sleepfix.c), which found and proved these on the Mac mini G4; shortened for the iBook G4 with
 * the help of Claude (Anthropic), December 2026:
 *  - Intrepid's own controller (usb@1a: here the keyboard and the trackpad) stops its clock at sleep, which hangs
 *    the Mac. Without its "power managed" mark it sleeps as the others do.
 *  - The NEC controllers forget their PCI settings and their registers, and Apple's driver then hangs at its first
 *    access. Both are saved after its sleep and put back before its wake.
 *  - The NEC controllers sleep armed: remote wakeup on, PME on, D3, as under Mac OS X. A device on them can then wake
 *    the Mac, and on the mini they keep their state, so nothing on them should be disconnected.
 *  - Intrepid's controller sleeps with remote wakeup on, and its ports wake the Mac through FCR3, FCR1's pads
 *    suspended. That has to happen right around the CPU's sleep. Only ports with a device: on the mini an empty one
 *    woke it at the wrong time.
 */
#include <DriverServices.h>
#include <NameRegistry.h>
#include <PCI.h>
#include <Power.h>
#include "usbwake.h"

typedef OSStatus (*PowerProc)(UInt32 message, void *param, UInt32 refCon, RegEntryID *node);
#define L(a) (*(volatile UInt32 *)(a))
#define kPowerManaged 0x10000000UL

static Boolean InRAM(UInt32 a) { return a >= 0x3000 && a < L(0x108) - 4 && !(a & 3); }
static Boolean IsCode(UInt32 a) { return InRAM(a) || (a >= 0xFFC00000 && !(a & 3)); }
static UInt32 Get(UInt32 a)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1\n\teieio" : "=r"(v) : "r"(a) : "memory");
    return v;
}
static void Put(UInt32 a, UInt32 v) { __asm__ volatile("stwbrx %0,0,%1\n\teieio" : : "r"(v), "r"(a) : "memory"); }

/* The OHCI registers Apple's driver sets once, at startup. HcControl (4) comes last. */
static const UInt8 kOhci[] = { 0x34, 0x40, 0x44, 0x18, 0x20, 0x28, 0x48, 0x4C, 0x10, 0x04 };
#define kOhciCount ((int)sizeof(kOhci))
static struct { UInt32 entry; PowerProc original; UInt32 config[16], ohci[kOhciCount], power; RegEntryID *node; Boolean saved; } gKept[4];
static Boolean gQuiet, (*gLidClosed)(void);
static Boolean Quiet(void) { if (!gQuiet && gLidClosed) gQuiet = gLidClosed(); return gQuiet; }
static int gKeptCount;
static struct { UInt32 base, wake, pads; PowerProc original; Boolean armed; } gOwn;    /* Intrepid's own controller */
static UInt32 gLost, gRestored;
static UsbWakeSeen gSeen;                               /* for the log */

static void Wait(Duration ms)
{
    AbsoluteTime end = AddDurationToAbsolute(ms * durationMillisecond, UpTime());
    while (AbsoluteToDuration(SubAbsoluteFromAbsolute(end, UpTime())) > 0) {}
}

/* The control word of the PCI power capability, or 0. */
static UInt32 PowerWord(RegEntryID *node)
{
    UInt32 v = 0, at;
    int n;
    if (ExpMgrConfigReadLong(node, (LogicalAddress)4, &v) != noErr || !(v & 0x00100000)) return 0;
    if (ExpMgrConfigReadLong(node, (LogicalAddress)0x34, &v) != noErr) return 0;
    for (at = v & 0xFC, n = 0; at >= 0x40 && n < 16; n++) {
        if (ExpMgrConfigReadLong(node, (LogicalAddress)at, &v) != noErr) return 0;
        if ((v & 0xFF) == 1) return at + 4;
        at = (v >> 8) & 0xFC;
    }
    return 0;
}

/* After Apple's driver has put the controller to sleep. */
static void Arm(int i, RegEntryID *node)
{
    UInt32 base = gKept[i].config[4] & ~0xFFFUL, v = 0;
    int k;
    for (k = 0; k < 4; k++) gSeen.nec[i].before[k] = Get(base + 0x54 + 4 * k);
    Put(base + 0x04, Get(base + 0x04) & ~0x3CUL);       /* no more lists */
    Wait(1);
    Put(base + 0x50, gQuiet ? 0x80000000 : 0x8000);     /* Clear- or SetRemoteWakeupEnable */
    Put(base + 0x04, gQuiet ? 0xC0 : 0x6C0);            /* suspended; remote wakeup connected and enabled */
    Wait(3);
    Put(base + 0x14, 0x80000000);                       /* no interrupts */
    gKept[i].power = PowerWord(node);
    gKept[i].node = node;
    if (gKept[i].power && ExpMgrConfigReadLong(node, (LogicalAddress)gKept[i].power, &v) == noErr)
        (void)ExpMgrConfigWriteLong(node, (LogicalAddress)gKept[i].power, (v & 0xFFFF0000) | (gQuiet ? 0x8003 : 0x8103));  /* PME on, D3 */
}

/* With the lid closed nothing on USB (a Bluetooth mouse, say) may wake the Mac. Called at the start of a sleep; the lid is asked
 * again when each controller goes to sleep, as the PMU may not know yet that it was closed. */
void UsbWakeBegin(Boolean (*lidClosed)(void)) { gLidClosed = lidClosed; gQuiet = false; }
Boolean UsbWakeIsQuiet(void) { return gQuiet; }

/* Right after a wake, everything still asleep: did something on USB ask for it? Only what was allowed to counts. */
Boolean UsbWakeAsked(void)
{
    UInt32 v;
    int i;
    if (gOwn.wake && (gSeen.fcr3After & ~gSeen.fcr3Before & 0x70700000)) return true;
    for (i = 0; i < gKeptCount; i++)
        if (gKept[i].power && ExpMgrConfigReadLong(gKept[i].node, (LogicalAddress)gKept[i].power, &v) == noErr && (v & 0x8100) == 0x8100) return true;
    return false;
}
/* Takes that back, and lets nothing on USB ask again in this sleep. */
void UsbWakeSilence(void)
{
    UInt32 v;
    int i;
    gQuiet = true;
    gOwn.wake = gOwn.pads = 0;
    /* A device that woke Intrepid's controller left it resuming. It may not go straight back: resume, run, suspend. */
    if (gOwn.armed) {
        v = Get(gOwn.base + 0x04) & ~0x400UL;           /* no more remote wakeup */
        if ((v & 0xC0) == 0x40) {
            Wait(20);
            v &= ~0xFCUL;                               /* no lists */
            Put(gOwn.base + 0x04, v | 0x80);
            Wait(5);
        }
        Put(gOwn.base + 0x04, v | 0xC0);
        Wait(5);
        Put(gOwn.base + 0x0C, 8);                       /* the resume is dealt with */
    }
    for (i = 0; i < gKeptCount; i++)
        if (gKept[i].power && ExpMgrConfigReadLong(gKept[i].node, (LogicalAddress)gKept[i].power, &v) == noErr)
            (void)ExpMgrConfigWriteLong(gKept[i].node, (LogicalAddress)gKept[i].power, (v & 0xFFFF0000) | 0x8003);
}

/* Before anything else touches it. */
static void Disarm(int i, RegEntryID *node)
{
    UInt32 v = 0;
    if (!gKept[i].power) return;
    if (ExpMgrConfigReadLong(node, (LogicalAddress)gKept[i].power, &v) == noErr) {
        gSeen.nec[i].power = v;                         /* bit 15: it asked for the wake */
        (void)ExpMgrConfigWriteLong(node, (LogicalAddress)gKept[i].power, (v & 0xFFFF0000) | 0x8000);  /* D0 */
        Wait(10);
    }
    gKept[i].power = 0;
}

static void OhciRestore(int i)
{
    UInt32 base = gKept[i].config[4] & ~0xFFFUL, ports;
    int k, n;
    for (k = 0; k < 4; k++) gSeen.nec[i].after[k] = Get(base + 0x54 + 4 * k);
    gSeen.nec[i].status = Get(base + 0x0C);
    if (Get(base + 0x18) == gKept[i].ohci[3]) {         /* HcHCCA is still there: it kept its state */
        Put(base + 0x10, gKept[i].ohci[8] | 0x80000000); /* the interrupts, which Arm turned off */
        return;
    }
    gLost++;
    Put(base + 0x08, 1);                                /* HostControllerReset */
    for (n = 0; n < 1000 && (Get(base + 0x08) & 1); n++) {}
    for (k = 0; k < kOhciCount; k++)
        Put(base + kOhci[k], kOhci[k] == 0x04 ? gKept[i].ohci[k] | 0xC0 : gKept[i].ohci[k]);     /* suspended: Apple's driver resumes it */
    Put(base + 0x50, 0x10000);                          /* SetGlobalPower */
    ports = Get(base + 0x48) & 0xFF;
    for (n = 0; n < (int)ports && n < 15; n++) Put(base + 0x54 + 4 * n, 0x100);
    gRestored++;
}

static OSStatus Kept(UInt32 message, void *param, UInt32 refCon, RegEntryID *node)
{
    UInt32 id = 0;
    OSStatus err;
    int i, k;
    for (i = 0; i < gKeptCount && gKept[i].entry != (UInt32)node - 0x14; i++) {}
    if (i == gKeptCount) return kPowerMgtMessageNotHandled;
    if (message == kSleepWakeUp && gKept[i].saved) {
        gKept[i].saved = false;
        Disarm(i, node);
        if (ExpMgrConfigReadLong(node, (LogicalAddress)0, &id) == noErr && id == gKept[i].config[0]) {
            for (k = 15; k >= 1; k--)                   /* the command word last; 2 is read-only */
                if (k != 2) (void)ExpMgrConfigWriteLong(node, (LogicalAddress)(k * 4), gKept[i].config[k]);
            OhciRestore(i);
        }
    }
    err = gKept[i].original(message, param, refCon, node);
    if (message == kSleepDemand) {
        OSStatus bad = noErr;
        for (k = 0; k < 16; k++)
            if (ExpMgrConfigReadLong(node, (LogicalAddress)(k * 4), &gKept[i].config[k]) != noErr) bad = paramErr;
        if (bad == noErr && (gKept[i].config[1] & 2) && (gKept[i].config[4] & ~0xFFFUL)) {
            for (k = 0; k < kOhciCount; k++) gKept[i].ohci[k] = Get((gKept[i].config[4] & ~0xFFFUL) + kOhci[k]);
            gKept[i].saved = true;
            (void)Quiet();
            if (err == noErr) Arm(i, node);
        }
    }
    return err;
}

/* ---- Intrepid's own controller ---- */
#define kFcr1 0x8000003CUL
#define kFcr3 0x80000044UL

static OSStatus Own(UInt32 message, void *param, UInt32 refCon, RegEntryID *node)
{
    OSStatus err;
    UInt32 v = 0;
    if (!gOwn.original) return kPowerMgtMessageNotHandled;
    if (message == kSleepWakeUp && gOwn.armed) {
        gOwn.armed = false;
        gOwn.wake = gOwn.pads = 0;
        gSeen.ownStatus = Get(gOwn.base + 0x0C);
        gSeen.ownAfter[0] = Get(gOwn.base + 0x54);
        gSeen.ownAfter[1] = Get(gOwn.base + 0x58);
        if (gSeen.ownStatus & 8) Put(gOwn.base + 0x0C, 8);      /* the resume is dealt with */
        Put(gOwn.base + 0x10, 0x80000000);                      /* interrupts on again */
    }
    err = gOwn.original(message, param, refCon, node);
    if (message == kSleepDemand && err == noErr && gSeen.cpuHook > 0 &&
        ExpMgrConfigReadLong(node, (LogicalAddress)0x10, &v) == noErr && (v & ~0xFFFUL)) {
        gOwn.base = v & ~0xFFFUL;
        gSeen.ownControl = Get(gOwn.base + 0x04);
        gSeen.ownBefore[0] = Get(gOwn.base + 0x54);
        gSeen.ownBefore[1] = Get(gOwn.base + 0x58);
        gOwn.wake = gOwn.pads = 0;
        if (gSeen.ownBefore[0] & 1) { gOwn.wake |= 0x000F0000; gOwn.pads |= 0x10; }
        if (gSeen.ownBefore[1] & 1) { gOwn.wake |= 0x0F000000; gOwn.pads |= 0x20; }
        if (Quiet()) gOwn.wake = gOwn.pads = 0;
        if (gOwn.wake) {
            Put(gOwn.base + 0x04, Get(gOwn.base + 0x04) | 0x600);       /* remote wakeup */
            Put(gOwn.base + 0x14, 0x80000000);
            gOwn.armed = true;
        }
    }
    return err;
}

/* ---- around the CPU's sleep: via-pmu-99 calls MPCpuPlugin(12, 3) ---- */
typedef OSStatus (*CpuProc)(UInt32 what, UInt32 a, UInt32 b, UInt32 c, UInt32 d);
static CpuProc gCpu;

static void Spin(UInt32 ticks)                          /* of the timebase; UpTime is not safe here */
{
    UInt32 from, now;
    __asm__ volatile("mftb %0" : "=r"(from));
    do { __asm__ volatile("mftb %0" : "=r"(now)); } while (now - from < ticks);
}

static OSStatus CpuSleep(UInt32 what, UInt32 a, UInt32 b, UInt32 c, UInt32 d)
{
    UInt32 fcr1, fcr3;
    OSStatus err;
    if (what != 12 || a != 3 || !gOwn.wake) return gCpu(what, a, b, c, d);
    fcr3 = Get(kFcr3);
    fcr1 = Get(kFcr1);
    Put(kFcr3, fcr3 | gOwn.wake);
    Spin(100);
    Put(kFcr1, fcr1 | gOwn.pads);
    Spin(100);
    gSeen.fcr3Before = Get(kFcr3);
    err = gCpu(what, a, b, c, d);
    gSeen.fcr3After = Get(kFcr3);                       /* bits 20-22 and 28-30: what the ports saw */
    Put(kFcr1, (Get(kFcr1) & ~0x30UL) | (fcr1 & 0x30)); /* the pads as they were */
    Spin(100000);                                       /* 1 ms and more */
    Put(kFcr1, Get(kFcr1) | 0x40);                      /* the controller's clock */
    Put(kFcr3, fcr3 & ~gOwn.wake);
    (void)Get(kFcr3);
    return err;
}

/* via-pmu-99's data: a run of its names at 0x9D3, its import of MPCpuPlugin at 0x124. */
static Boolean HookIn(UInt32 from, UInt32 to)
{
    static const char kNames[] = "via-pmu-99\0thermal-info\0\n.i2c-uni-n";
    UInt32 a;
    unsigned k;
    for (a = (from & ~3UL) + 3; a + sizeof(kNames) < to; a += 4) {
        UInt32 slot = a - 0x9D3 + 0x124, proc;
        if (*(const char *)a != 'v' || a < from + 0x9D3 || (const char *)a == kNames) continue;
        for (k = 0; k < sizeof(kNames) - 1 && ((const char *)a)[k] == kNames[k]; k++) {}
        if (k < sizeof(kNames) - 1) continue;
        proc = L(slot);
        /* the live one, not a copy: its imports are filled in */
        if (!InRAM(proc) || !IsCode(L(proc)) || !InRAM(L(slot - 4)) || !InRAM(L(slot + 4))) continue;
        gCpu = (CpuProc)proc;
        L(slot) = (UInt32)CpuSleep;
        return true;
    }
    return false;
}

static UInt32 gPlugin;
static void HookCpu(void)
{
    UInt32 zone = L(0x2A6), end;
    if (gSeen.cpuHook) return;
    if (gPlugin) { gSeen.cpuHook = HookIn(gPlugin, gPlugin + 0xA00) ? 3 : -1; return; }
    end = InRAM(zone) && InRAM(L(zone) & ~3UL) ? L(zone) & ~3UL : 0x3000;
    gSeen.cpuHook = HookIn(0x3000, end) ? 1 : HookIn(end, L(0x108) - 4) ? 2 : -1;
}

long UsbWakePlugin(UInt32 data)
{
    gPlugin = data;
    HookCpu();
    return gSeen.cpuHook;
}

/* Apple's driver (ndrv -20776): its globals, if this handler is its own and it has the clock usb2. */
static UInt32 AppleUsbGlobals(UInt32 proc)
{
    UInt32 code = L(proc), toc = L(proc + 4), at;
    if (!IsCode(code) || L(code) != 0x7C0802A6 || L(code + 4) != 0xBF01FFE0) return 0;
    if (!InRAM(toc - 0x78) || !InRAM(at = L(toc - 0x78)) || !InRAM(at = L(at)) || !InRAM(at + 0x498)) return 0;
    return L(at + 0x494) == 0x75736232 ? at : 0;        /* 'usb2' */
}

void UsbWakePrepare(Boolean apply, UsbWakeReport *r)
{
    UInt32 globals = L(0xD18), e;
    long n = 0, usb = 0, cleared = 0, clear = 0, wrapped = 0;
    int k;
    if (!InRAM(globals)) return;
    if (apply) HookCpu();
    for (e = L(globals + 0x308); InRAM(e) && n < 64; e = L(e), n++) {
        UInt32 proc = L(e + 4), id = 0, own;
        const char *type = (const char *)(e + 0x28);
        Boolean isUsb = type[0] == 'u' && type[1] == 's' && type[2] == 'b' && type[3] == 0;
        if (r && n < 32) {
            for (k = 0; k < 15; k++) r->entry[n].type[k] = type[k];
            r->entry[n].type[15] = 0;
            r->entry[n].flags = L(e + 8);
            r->entry[n].priority = L(e + 16);
            r->entry[n].id = 0;
        }
        if (!isUsb) continue;
        usb++;
        if (ExpMgrConfigReadLong((RegEntryID *)(e + 0x14), (LogicalAddress)0, &id) != noErr) continue;
        if (r && n < 32) r->entry[n].id = id;
        if (proc == (UInt32)Own) { clear++; continue; }
        if (proc == (UInt32)Kept) { wrapped++; continue; }
        if (!InRAM(proc)) continue;
        if ((own = AppleUsbGlobals(proc)) != 0) {
            if (L(own + 0x488) & kPowerManaged) {
                if (apply) L(own + 0x488) &= ~kPowerManaged;
                cleared++;
            } else clear++;
            if (apply && id == 0x003F106B && !gOwn.original) {
                gOwn.original = (PowerProc)proc;
                L(e + 4) = (UInt32)Own;
                continue;
            }
        }
        if ((id & 0xFFFF) == 0x1033 && gKeptCount < 4) {
            if (apply) {
                gKept[gKeptCount].entry = e;
                gKept[gKeptCount].original = (PowerProc)proc;
                gKept[gKeptCount].saved = false;
                gKeptCount++;
                L(e + 4) = (UInt32)Kept;
            }
            wrapped++;
        }
    }
    if (!r) return;
    r->handlers = n;
    r->controllers = usb;
    r->clockCleared = cleared;
    r->clockWasClear = clear;
    r->wrapped = wrapped;
    r->lost = gLost;
    r->restored = gRestored;
    r->seen = gSeen;
}
