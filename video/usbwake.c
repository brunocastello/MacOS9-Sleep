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
static struct { UInt32 entry; PowerProc original; UInt32 config[16], ohci[kOhciCount]; Boolean saved; } gKept[4];
static int gKeptCount;
static UInt32 gLost, gRestored;

static void OhciRestore(int i)
{
    UInt32 base = gKept[i].config[4] & ~0xFFFUL, ports;
    int k, n;
    if (Get(base + 0x18) == gKept[i].ohci[3]) return;   /* HcHCCA is still there: it kept its state */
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
        }
    }
    return err;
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
        if (proc == (UInt32)Kept) { wrapped++; continue; }
        if (!InRAM(proc)) continue;
        if ((own = AppleUsbGlobals(proc)) != 0) {
            if (L(own + 0x488) & kPowerManaged) {
                if (apply) L(own + 0x488) &= ~kPowerManaged;
                cleared++;
            } else clear++;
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
}
