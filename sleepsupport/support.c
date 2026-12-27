/* Sleep Support: lets a Mac that Mac OS 9 was never made for sleep, without a change to the Mac OS ROM file.
 *
 * Loaded once at startup by loader.c. Only on a Mac in the table below, and only if every piece is the one
 * it knows, it changes the ROM's drivers in memory and then lets go of the hold that keeps the Mac awake. In any other
 * case it changes nothing, and the Mac goes on refusing to sleep, as without it.
 * Written with the help of Claude (Anthropic). */
#include <CodeFragments.h>
#include <Devices.h>
#include <DriverServices.h>
#include <Gestalt.h>
#include <MixedMode.h>
#include <NameRegistry.h>
#include <Power.h>
#include "sleepsupport.h"
#include "words.h"

static const char *const kMacs[] = {
    "PowerBook6,7",                         /* iBook G4, mid 2005 */
#ifdef SLEEP_SUPPORT_EMULATOR
    "PowerMac3,1",                          /* QEMU's mac99, to test the search only */
#endif
};

#define L(a) (*(volatile UInt32 *)(a))
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
static SupportStatus gStatus;

static Boolean InRAM(UInt32 a) { return a >= 0x3000 && a < L(0x108) - 4 && !(a & 3); }
static Boolean Same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* ---- words in memory ---- */
/* 1: all as they were; 2: all changed already; 0: something else, or not in RAM */
static int Check(UInt32 code, const Word *w, int n)
{
    int i, old = 0, now = 0;
    for (i = 0; i < n; i++) {
        if (!InRAM(code + w[i].at)) return 0;
        old += L(code + w[i].at) == w[i].old;
        now += L(code + w[i].at) == w[i].now;
    }
    return old == n ? 1 : now == n ? 2 : 0;
}
static void Change(UInt32 code, const Word *w, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        UInt32 a = code + w[i].at;
        L(a) = w[i].now;
        __asm__ volatile("dcbst 0,%0\n\tsync\n\ticbi 0,%0\n\tsync\n\tisync" : : "r"(a) : "memory");
    }
}

/* ---- which Mac ---- */
static Boolean KnownMac(void)
{
    RegEntryID root;
    RegPropertyValueSize size = 0;
    char text[256];
    Boolean known = false;
    int i;
    RegistryEntryIDInit(&root);
    if (RegistryCStrEntryLookup(NULL, "Devices:device-tree", &root) != noErr) return false;
    if (RegistryPropertyGetSize(&root, "compatible", &size) == noErr && size > 0 && size < sizeof(text) &&
        RegistryPropertyGet(&root, "compatible", text, &size) == noErr) {
        text[size] = 0;
        for (i = 0; i < 31 && text[i]; i++) gStatus.model[i] = text[i];
        gStatus.model[i] = 0;
        for (i = 0; i < COUNT(kMacs); i++) if (Same(text, kMacs[i])) known = true;
    }
    RegistryEntryIDDispose(&root);
    return known;
}

/* ---- the Power Manager and its plugin via-pmu-99 ---- */
typedef void (*AcknowledgeProc)(Boolean hold);
static AcknowledgeProc gAcknowledge;

static Boolean FindPowerManager(void)
{
    CFragConnectionID id;
    Ptr start = 0, symbol = 0;
    CFragSymbolClass kind;
    Str255 message;
    if (GetSharedLibrary("\pNativePowerMgrLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, message) != noErr) return false;
    if (FindSymbol(id, "\pPMBridgeAcknowledge", &symbol, &kind) != noErr || !InRAM((UInt32)symbol)) return false;
    gAcknowledge = (AcknowledgeProc)symbol;
    return InRAM(L(0xD18)) && InRAM(L(0xD18) + 0x538);
}

/* The Power Manager keeps the address of its plugin's dispatch table in the variable that -0x10C(r2) points to. */
static Boolean FindPlugin(void)
{
    UInt32 toc = L((UInt32)gAcknowledge + 4), slot, table, data, first;
    if (!InRAM(toc - 0x10C)) return false;
    slot = L(toc - 0x10C);
    if (!InRAM(slot)) return false;
    table = L(slot);
    if (!InRAM(table)) return false;
    data = table - 0x6E0;
    if (!InRAM(data) || !Same((const char *)(data + 0x9D3), "via-pmu-99")) return false;
    first = L(table + 0x10);                /* its first routine starts at 0x748 of the code */
    if (first != data + 0x328 || !InRAM(L(first))) return false;
    gStatus.plugin = data;
    gStatus.pluginCode = L(first) - 0x748;
    return true;
}

/* ---- the screen drivers ---- */
typedef OSErr (*InformationProc)(DriverRefNum, UnitNumber *, DriverFlags *, DriverOpenCount *, StringPtr, RegEntryID *,
                                 CFragSystem7Locator *, CFragConnectionID *, DriverEntryPointPtr *, DriverDescription *);
static Boolean IsNamed(ConstStr255Param a, ConstStr255Param b)
{
    int i;
    for (i = 0; i <= b[0]; i++) if (a[i] != b[i]) return false;
    return true;
}
static UInt32 gGenericCode;
static Boolean LookAtDisplays(void)
{
    CFragConnectionID id;
    Ptr start = 0, symbol = 0;
    CFragSymbolClass kind;
    Str255 text;
    InformationProc information;
    short units = *(volatile short *)0x1D2, i;
    if (GetSharedLibrary("\pDriverLoaderLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, text) != noErr) return false;
    if (FindSymbol(id, "\pGetDriverInformation", &symbol, &kind) != noErr) return false;
    information = (InformationProc)symbol;
    for (i = 0; i < units; i++) {
        UnitNumber unit;
        DriverFlags flags;
        DriverOpenCount opened = 0;
        RegEntryID device;
        CFragSystem7Locator place;
        CFragConnectionID fragment;
        DriverEntryPointPtr entry = 0;
        DriverDescription description;
        text[0] = 0;
        if (information((DriverRefNum)~i, &unit, &flags, &opened, text, &device, &place, &fragment, &entry, &description) != noErr) continue;
        if (IsNamed(text, "\p.Display_Snowy") && opened) gStatus.ourDrivers++;
        if (IsNamed(text, "\p.Display_Video_Apple_COFB")) {
            gStatus.genericDrivers++;
            gStatus.genericOpen = opened;
            if (InRAM((UInt32)entry)) gGenericCode = L((UInt32)entry) - 0x33C;      /* DoDriverIO */
        }
    }
    return true;
}

/* ---- the Ethernet driver ---- */
/* With no cable it waits 200 x 20 ms for the link: 50 do. Open Transport runs the driver from the property's own memory (seen
 * in the first test: a changed copy put in its place was never used), so the word is changed right there. */
typedef OSStatus (*PropertyPointerProc)(const RegEntryID *, const char *, void **, RegPropertyValueSize *);
static long ShortenEthernet(void)
{
    static const Word kWait[] = { { 0x80 + 0x24AC, 0x2C1F00C8, 0x2C1F0032 } };      /* cmpwi r31,200 -> 50 */
    static const char kName[] = "lanLib,AAPL,MacOS,PowerPC";
    RegEntryIter cookie;
    RegEntryID entry;
    Boolean done = false;
    long result = 0;
    CFragConnectionID id;
    Ptr start = 0, symbol = 0;
    CFragSymbolClass kind;
    Str255 message;
    if (GetSharedLibrary("\pNameRegistryLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, message) != noErr) return -1;
    if (FindSymbol(id, "\pRegistryPropertyGetPtr", &symbol, &kind) != noErr) return -2;
    if (RegistryEntryIterateCreate(&cookie) != noErr) return -3;
    RegistryEntryIDInit(&entry);
    while (result == 0 && RegistryEntrySearch(&cookie, kRegIterContinue, &entry, &done, kName, NULL, 0) == noErr && !done) {
        void *driver = 0;
        RegPropertyValueSize size = 0;
        if (((PropertyPointerProc)symbol)(&entry, kName, &driver, &size) == noErr && size > 0x2530 &&
            InRAM((UInt32)driver) && L((UInt32)driver) == 'Joy!') {
            gStatus.ethernetAt = (UInt32)driver;
            result = Check((UInt32)driver, kWait, 1);
            if (result == 1) Change((UInt32)driver, kWait, 1);
        }
        RegistryEntryIDDispose(&entry);
        RegistryEntryIDInit(&entry);
    }
    RegistryEntryIterateDispose(&cookie);
    return result;
}

/* ---- at every sleep ---- */
/* The sleep queue is called before any device is asked or put to sleep. */
static pascal long OnSleep(long message, SleepQRecPtr record)
{
    (void)record;
    switch ((short)message) {
    case sleepRequest: gStatus.requests++; UsbWakePrepare(true, NULL); break;
    case sleepDemand:  gStatus.demands++;  UsbWakePrepare(true, NULL); break;
    case sleepWakeUp:  gStatus.wakes++; break;
    }
    return 0;
}
static RoutineDescriptor gOnSleep = BUILD_ROUTINE_DESCRIPTOR(uppSleepQProcInfo, OnSleep);
static SleepQRec gQueue;

static long Start(void)
{
    int plugin, generic;
    if (!KnownMac()) return kSupportUnknownMac;
    if (!FindPowerManager()) return kSupportNoPowerManager;
    if (!FindPlugin()) return kSupportNoPowerPlugin;
    plugin = Check(gStatus.pluginCode, kPowerPlugin, COUNT(kPowerPlugin));
    if (plugin == 2) return kSupportDoneByROM;
    if (plugin != 1) return kSupportOtherPowerPlugin;
    gStatus.holdBefore = L(L(0xD18) + 0x538);
    /* Only our own driver can start the graphics chip again. */
    if (!LookAtDisplays()) return kSupportNoDisplayDriver;
#ifndef SLEEP_SUPPORT_EMULATOR
    if (gStatus.ourDrivers != 1) return kSupportNoDisplayDriver;
#endif
    if (gStatus.genericDrivers > 1) return kSupportOtherSecondDisplay;
    generic = gStatus.genericDrivers ? Check(gGenericCode, kGenericVideo, COUNT(kGenericVideo)) : 2;
    if (generic == 0) return kSupportOtherSecondDisplay;

    if (UsbWakePlugin(gStatus.plugin) <= 0) return kSupportNoCpuHook;
    gQueue.sleepQType = slpQType;
    gQueue.sleepQProc = (SleepQUPP)&gOnSleep;
    SleepQInstall(&gQueue);
    Change(gStatus.pluginCode, kPowerPlugin, COUNT(kPowerPlugin));
    gStatus.words = COUNT(kPowerPlugin);
    gStatus.ethernet = ShortenEthernet();
    if (generic == 1) {                     /* last of all: the driver no longer takes its hold, and the one it has goes */
        Change(gGenericCode, kGenericVideo, COUNT(kGenericVideo));
        if (gStatus.genericOpen && gStatus.holdBefore) gAcknowledge(false);
    }
#ifdef SLEEP_SUPPORT_EMULATOR
    /* QEMU's case is always open, which refuses a sleep before anyone is asked: call it as the Power Manager would */
    (void)CallUniversalProc((UniversalProcPtr)gQueue.sleepQProc, uppSleepQProcInfo, (long)sleepRequest, &gQueue);
    (void)CallUniversalProc((UniversalProcPtr)gQueue.sleepQProc, uppSleepQProcInfo, (long)sleepWakeUp, &gQueue);
#endif
    gStatus.holdAfter = L(L(0xD18) + 0x538);
    return kSupportReady;
}

static pascal void Entry(void)
{
    THz zone = SystemZone();
    gStatus.magic = kSupportMagic;
    gStatus.usb = UsbWakePrepare;
    gStatus.here = (UInt32)&gStatus;
    gStatus.zoneFrom = (UInt32)zone;
    gStatus.zoneTo = (UInt32)zone->bkLim;
    (void)NewGestaltValue(kSupportSelector, (long)&gStatus);
    gStatus.state = Start();
}
/* loader.c, 68K code, calls this */
RoutineDescriptor SleepSupportEntry = BUILD_ROUTINE_DESCRIPTOR(kPascalStackBased, Entry);
