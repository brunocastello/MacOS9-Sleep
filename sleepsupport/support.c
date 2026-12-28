/* Sleep Support: lets a Mac that Mac OS 9 was never made for sleep, without a change to the Mac OS ROM file.
 *
 * Loaded once at startup by loader.c. Only on a Mac in the table below, and only if every piece is the one
 * it knows, it changes the ROM's drivers in memory and then lets go of the hold that keeps the Mac awake. In any other
 * case it changes nothing, and the Mac goes on refusing to sleep, as without it.
 * Written with the help of Claude (Anthropic). */
#include <AppleEvents.h>
#include <CodeFragments.h>
#include <Devices.h>
#include <DriverServices.h>
#include <Gestalt.h>
#include <MixedMode.h>
#include <NameRegistry.h>
#include <Notification.h>
#include <Power.h>
#include <Timer.h>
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
static short gOurs, gOursToo;               /* the numbers of our screen drivers: the panel's, the external monitor's or 0 */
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
        if (IsNamed(text, "\p.Display_Snowy") && opened) { gStatus.ourDrivers++; gOurs = (short)~i; }
        if (IsNamed(text, "\p.Display_Snowy_2") && opened) gOursToo = (short)~i;
        if (IsNamed(text, "\p.Display_Video_Apple_COFB")) {
            gStatus.genericDrivers++;
            gStatus.genericOpen = opened;
            if (InRAM((UInt32)entry)) gGenericCode = L((UInt32)entry) - 0x33C;      /* DoDriverIO */
        }
    }
    return true;
}

/* Our screen driver, if it is one that leaves the chip to us. */
static Boolean AskDriver(short ref, Boolean (*use)(const SleepPartner *))
{
    static SleepPartner partner;
    CntrlParam pb;
    int i;
    for (i = 0; i < (int)sizeof(pb); i++) ((char *)&pb)[i] = 0;
    for (i = 0; i < (int)sizeof(partner); i++) ((char *)&partner)[i] = 0;
    pb.ioCRefNum = ref;
    pb.csCode = kSleepPartnerCode;
    *(SleepPartner **)pb.csParam = &partner;
    return PBStatusSync((ParmBlkPtr)&pb) == noErr && use(&partner);
}

/* ---- the Ethernet driver ---- */
/* With no cable it waits 200 x 20 ms for the link: 50 do. When extensions load, Open Transport already has a copy of the driver in
 * the system heap and runs it there; another one is the property in the Name Registry (both seen in the emulator, the first
 * also on the iBook). Every copy in the system heap is changed. Returns how many. */
static long ShortenEthernet(void)
{
    static const Word kBefore[] = { { 0x80 + 0x249C, 0x809D0004, 0 }, { 0x80 + 0x24A0, 0x80610038, 0 }, { 0x80 + 0x24A4, 0x48003BE9, 0 }, { 0x80 + 0x24A8, 0x80410014, 0 } };
    static const Word kWait[] = { { 0x80 + 0x24AC, 0x2C1F00C8, 0x2C1F0032 } };      /* cmpwi r31,200 -> 50 */
    UInt32 a, end = (UInt32)SystemZone()->bkLim - 0x2600;
    long found = 0;
    for (a = 0x3000; a < end; a += 4) {
        if (L(a) != 'Joy!' || L(a + 4) != 'peff' || L(a + 8) != 'pwpc') continue;
        if (Check(a, kBefore, COUNT(kBefore)) != 1 || Check(a, kWait, 1) != 1) continue;
        Change(a, kWait, 1);
        if (found < COUNT(gStatus.ethernetAt)) gStatus.ethernetAt[found] = a;
        found++;
    }
    return found;
}

/* ---- the lid ---- */
/* The Power Manager's plugin asks the PMU: its routine IsClamshellClosed, at 0x3848 of the code. */
typedef Boolean (*LidProc)(void);
static struct { UInt32 code, toc, environment; } gLid;      /* as a pointer to a function */
static Boolean LidClosed(void) { return gLid.code && ((LidProc)&gLid)(); }

/* The Power Manager asks the same routine, through its plugin's table. Its WaitForClamshellOpen does so as the last step of a
 * wake, and while the answer is "closed" it goes straight into the next sleep, a tick after the wake. The PMU can still say
 * "closed" when the lid was just opened, and that second sleep leaves the trackpad and the sound codec broken (logs of
 * 2026-12-28). So its first question after a wake is answered with "open"; if the lid is really closed, the timer below
 * finds out when the wake is over. */
#define kLidEntry (0x6E0 + 0x84)
static volatile Boolean gFirstAsk;
static Boolean LidForPowerManager(void)
{
    Boolean closed = LidClosed();
    if (!gFirstAsk) return closed;
    gFirstAsk = false;
    if (closed) gStatus.kept++;
    return false;
}

/* A mouse can wake the Mac after the lid was closed on its sleep: then it goes to sleep again, as by the Finder's menu. Not by a
 * wake handler of the plugin, which would do it at once: on the iBook the wake after such a second sleep hung.
 * The timer lets the wake finish; the notification leads to a time at which Apple events can be sent. */
#ifdef SLEEP_SUPPORT_EMULATOR
#define kAgainDelay 45000                   /* when the Finder is there */
#else
#define kAgainDelay 20000                   /* the Finder is busy until then and would obey late, the lid open again */
#endif
#define kAgainMost 3                        /* wakes under a closed lid in a row; then it stays awake */
static int gInARow, gTries;
static TMTask gTimer;
static NMRec gNotice;

/* the command as the Finder's own dictionary has it: 'fndr' 'slep' */
static OSErr AskFinder(AEEventClass suite)
{
    static const OSType kFinder = 'MACS';
    AEAddressDesc finder;
    AppleEvent event, reply;
    OSErr err = AECreateDesc(typeApplSignature, &kFinder, sizeof(kFinder), &finder);
    if (err != noErr) return err;
    err = AECreateAppleEvent(suite, 'slep', &finder, kAutoGenerateReturnID, kAnyTransactionID, &event);
    AEDisposeDesc(&finder);
    if (err != noErr) return err;
#ifdef SLEEP_SUPPORT_EMULATOR
    err = AESend(&event, &reply, kAEWaitReply | kAENeverInteract, kAENormalPriority, 600, NULL, NULL);
    if (err == noErr) {                     /* what the Finder says to it */
        DescType type;
        Size size;
        SInt32 number = 0;
        if (AEGetParamPtr(&reply, keyErrorNumber, typeLongInteger, &type, &number, sizeof(number), &size) == noErr) err = (OSErr)number;
        AEDisposeDesc(&reply);
    }
#else
    err = AESend(&event, &reply, kAENoReply | kAENeverInteract, kAENormalPriority, kAEDefaultTimeout, NULL, NULL);
#endif
    AEDisposeDesc(&event);
    return err;
}
static pascal void Noticed(NMRecPtr notice)
{
    (void)NMRemove(notice);
#ifndef SLEEP_SUPPORT_EMULATOR
    if (!LidClosed()) { gInARow = 0; return; }
    if (gTries == 0 && ++gInARow > kAgainMost) return;
#else
    gStatus.lidAtWake = (UInt32)AskFinder('xxxx');        /* a command it cannot know, to compare */
    gStatus.quiet = (UInt32)AskFinder('FNDR');
#endif
    gStatus.againError = AskFinder('fndr');
    if (gStatus.againError == noErr) gStatus.again++;
    else if (++gTries < 5) PrimeTime((QElemPtr)&gTimer, kAgainDelay);      /* the program in front could not send it */
}
static RoutineDescriptor gNoticed = BUILD_ROUTINE_DESCRIPTOR(uppNMProcInfo, Noticed);
static pascal void Later(TMTaskPtr task)
{
    (void)task;
    gNotice.qType = nmType;
    gNotice.nmResp = (NMUPP)&gNoticed;
    (void)NMInstall(&gNotice);
}
static RoutineDescriptor gLater = BUILD_ROUTINE_DESCRIPTOR(uppTimerProcInfo, Later);
/* a new sleep: what is left of the last wake must not run in it or after it */
static void Asleep(void)
{
    gFirstAsk = false;
    if (gStatus.lid != 1) return;
    RmvTime((QElemPtr)&gTimer);
    (void)NMRemove(&gNotice);
    InsTime((QElemPtr)&gTimer);
}
/* The lid is judged when the timer ends, not now: the PMU's answer can be old. */
static void Awake(void)
{
    if (gStatus.lid != 1) return;
    Asleep();
    gStatus.lidAtWake = LidClosed();
    gFirstAsk = gStatus.lidHook == 1;
    gTries = 0;
    PrimeTime((QElemPtr)&gTimer, kAgainDelay);
}
static void WatchLid(void)
{
    static const Word kIsClosed[] = { { 0x3848, 0x7C0802A6, 0 }, { 0x385C, 0x38A000DC, 0 }, { 0x3894, 0x546307FF, 0 } };
    if (Check(gStatus.pluginCode, kIsClosed, COUNT(kIsClosed)) != 1) { gStatus.lid = -1; return; }
    gLid.toc = L(L(gStatus.plugin + 0x6E0 + 0x10) + 4);
    gLid.code = gStatus.pluginCode + 0x3848;
    {
        UInt32 entry = gStatus.plugin + kLidEntry, routine = L(entry);
        if (InRAM(routine) && L(routine) == gLid.code) { L(entry) = (UInt32)LidForPowerManager; gStatus.lidHook = 1; }
        else gStatus.lidHook = -1;
    }
    gTimer.tmAddr = (TimerUPP)&gLater;
    InsTime((QElemPtr)&gTimer);
    gStatus.lid = 1;
}

/* ---- at every sleep ---- */
static void Prepare(void)
{
    gStatus.lidClosed = LidClosed();
    UsbWakeBegin(LidClosed);
    UsbWakePrepare(true, NULL);
    DisplayPrepare();
}
/* The sleep queue is called before any device is asked or put to sleep. */
static pascal long OnSleep(long message, SleepQRecPtr record)
{
    (void)record;
    switch ((short)message) {
    case sleepRequest: gStatus.requests++; Prepare(); break;
    case sleepDemand:  gStatus.demands++;  Asleep(); Prepare(); break;
    case sleepWakeUp:  gStatus.wakes++; gStatus.quiet = UsbWakeIsQuiet(); Awake(); break;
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
    if (!AskDriver(gOurs, DisplayUse) || (gOursToo && !AskDriver(gOursToo, DisplayUseSecond))) return kSupportOldDisplayDriver;
#endif
    if (gStatus.genericDrivers > 1) return kSupportOtherSecondDisplay;
    generic = gStatus.genericDrivers ? Check(gGenericCode, kGenericVideo, COUNT(kGenericVideo)) : 2;
    if (generic == 0) return kSupportOtherSecondDisplay;

    if (UsbWakePlugin(gStatus.plugin) <= 0) return kSupportNoCpuHook;
    gQueue.sleepQType = slpQType;
    gQueue.sleepQProc = (SleepQUPP)&gOnSleep;
    SleepQInstall(&gQueue);
    WatchLid();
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
    PrimeTime((QElemPtr)&gTimer, kAgainDelay);      /* tries the event */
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
    gStatus.display = DisplayGetReport;
    gStatus.here = (UInt32)&gStatus;
    gStatus.zoneFrom = (UInt32)zone;
    gStatus.zoneTo = (UInt32)zone->bkLim;
    (void)NewGestaltValue(kSupportSelector, (long)&gStatus);
    gStatus.state = Start();
}
/* loader.c, 68K code, calls this */
RoutineDescriptor SleepSupportEntry = BUILD_ROUTINE_DESCRIPTOR(kPascalStackBased, Entry);
