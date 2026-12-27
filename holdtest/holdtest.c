/* HoldTest: the Power Manager holds sleep and dimming back although the CPU plugin is registered. This lets go of
 * that hold for about two minutes, to see whether the display then goes to sleep at its timeout and comes back when
 * the trackpad moves, and takes the hold again before it quits. While it runs the lid must stay open: the Mac would
 * really sleep. Log: "Hold Test" on the desktop. Written with the help of Claude (Anthropic).
 * Offsets: NativePowerMgrLib and via-pmu-99 1.2 of this Mac's ROM (docs/FINDINGS.md). */
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Folders.h>
#include <Script.h>
#include <Devices.h>
#include <Sound.h>
#include <Video.h>
#include <NameRegistry.h>
#include <CodeFragments.h>

#define LVDS_GEN_CNTL   0x02D0
#define kEvery          (5 * 60)
#define kSamples        18

static volatile UInt8 *gRegs;

static UInt32 Reg(UInt32 at)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1" : "=r"(v) : "r"(gRegs + at));
    __asm__ volatile("eieio");
    return v;
}

/* ---- the log, kept in memory so that no disk activity disturbs the timer ---- */
static char gText[24000];
static long gUsed = 0;
static void Put(const char *s) { while (*s && gUsed < (long)sizeof(gText)) gText[gUsed++] = *s++; }
static void Hex(UInt32 v)
{
    char s[10];
    int i;
    for (i = 0; i < 8; i++) s[i] = "0123456789ABCDEF"[(v >> (28 - 4 * i)) & 15];
    s[8] = ' '; s[9] = 0;
    Put(s);
}
static void Item(const char *what, UInt32 v) { Put(what); Put(" "); Hex(v); Put("\r"); }

/* the registers' address is in the node of the card itself */
static OSStatus FindCard(void)
{
    RegEntryIter cookie;
    RegEntryID entry;
    Boolean done = false;
    UInt32 assigned[40], mapped[8];
    RegPropertyValueSize size = sizeof(assigned), mappedSize = sizeof(mapped);
    UInt32 i;

    gRegs = 0;
    if (RegistryEntryIDInit(&entry) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) return paramErr;
    if (RegistryEntrySearch(&cookie, kRegIterSubTrees, &entry, &done, "name", "ATY,SnowyParent", 16) == noErr && !done &&
        RegistryPropertyGet(&entry, "assigned-addresses", assigned, &size) == noErr &&
        RegistryPropertyGet(&entry, "AAPL,address", mapped, &mappedSize) == noErr)
        for (i = 0; i * 5 + 4 < size / 4 && i < mappedSize / 4; i++)
            if ((assigned[i * 5] & 0xFF) == 0x18 && assigned[i * 5 + 4] >= 0x1000) gRegs = (volatile UInt8 *)mapped[i];
    (void)RegistryEntryIterateDispose(&cookie);
    return gRegs ? noErr : paramErr;
}

/* ---- the Power Manager's globals ---- */
static const UInt8 *PM(void)
{
    UInt32 at = *(volatile UInt32 *)0xD18, top = *(volatile UInt32 *)0x108;
    return at >= 0x1000 && !(at & 3) && at < top - 0x1000 ? (const UInt8 *)at : 0;
}
static UInt32 L(UInt32 at) { return *(volatile UInt32 *)(PM() + at); }
static UInt32 B(UInt32 at) { return *(volatile UInt8 *)(PM() + at); }

static void Sample(UInt32 start)
{
    UInt32 now = TickCount();
    Hex(now - start);
    if (PM()) {
        Hex(now - L(0x188));    /* since the display's last activity */
        Hex(now - L(0x1A));     /* since any activity */
        Hex(L(0x190));          /* the display's timeout, units of 15 s */
        Hex(L(0x538));          /* not 0: the Power Manager holds sleep and dimming back */
        Hex(B(0x194));          /* above 0: dimming disabled by a program */
        Hex(B(0x129));          /* bit 2: the display is asleep */
    }
    if (gRegs) Hex(Reg(LVDS_GEN_CNTL));
    Put("\r");
}

static OSErr Ask(short code, void *record)
{
    return Control((**GetMainDevice()).gdRefNum, code, &record);
}

static void Wait(UInt32 until)
{
    EventRecord e;
    while (TickCount() < until) (void)WaitNextEvent(updateMask, &e, 30, NULL);
}

/* via-pmu-99's own note, made at startup, that a CPU plugin was there: found by the strings in its data */
static void DriverNote(void)
{
    static const char want[] = "via-pmu-99\0thermal-info\0\n.i2c-uni-n";
    const char *at = (const char *)0x3000, *end = (const char *)(*(volatile UInt32 *)0x108 - 0x4000);
    long i;
    for (; at < end; at++) {
        if (*at != 'v') continue;
        for (i = 1; i < (long)sizeof(want) - 1 && at[i] == want[i]; i++) {}
        if (i < (long)sizeof(want) - 1 || (((UInt32)at - 0x9D3) & 3) || at == want) continue;
        Item("via-pmu-99 data at", (UInt32)at - 0x9D3);
        Item("  plugin seen", *(const UInt8 *)(at - 0x9D3 + 0x648));
    }
}

typedef void (*Acknowledge)(long running);
static Acknowledge Hold(void)
{
    CFragConnectionID id;
    Ptr start, symbol;
    Str255 message;
    CFragSymbolClass kind;
    OSErr err = GetSharedLibrary("\pPowerMgrLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, message);
    if (err == noErr) err = FindSymbol(id, "\pPMBridgeAcknowledge", &symbol, &kind);
    Item("PMBridgeAcknowledge: error", (UInt32)(long)err);
    return err == noErr ? (Acknowledge)symbol : NULL;
}

static Boolean Save(void);
static Boolean Asleep(void) { return (B(0x129) & 4) != 0; }

static void Run(void)
{
    UInt32 start;
    int i;
    VDSyncInfoRec sync;
    Acknowledge hold;

    (void)FindCard();
    DriverNote();
    Item("globals", (UInt32)PM());
    if (!PM()) return;
    hold = Hold();
    if (!hold || L(0x538) != 1) { Item("nothing was changed; held", L(0x538)); return; }
    (*hold)(0);
    Item("held after letting go", L(0x538));
    Put("\rtime     display  any      timeout  held     disabled asleep   light\r");
    start = TickCount();
    for (i = 0; i <= kSamples; i++) {
        Wait(start + (UInt32)i * kEvery);
        Sample(start);
    }
    (void)Save();
    if (Asleep()) {
        SysBeep(10);
        Put("waiting for the trackpad\r");
        start = TickCount();
        while (Asleep() && TickCount() - start < 60 * 60) Wait(TickCount() + 15);
        Sample(start);
        Put(Asleep() ? "did not come back by itself\r" : "came back\r");
    } else Put("the display never went to sleep\r");
    (*hold)(1);                         /* as it was */
    Item("held again", L(0x538));
    if (gRegs && !(Reg(LVDS_GEN_CNTL) & 0x00080000UL)) {
        sync.csMode = 0; sync.csFlags = 7;
        Item("light forced on: error", (UInt32)(long)Ask(cscSetSync, &sync));
    }
}

static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pHold Test", &spec);
    (void)FSpDelete(&spec);
    if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) != noErr || FSpOpenDF(&spec, fsWrPerm, &file) != noErr) return false;
    ok = FSWrite(file, &n, gText) == noErr;
    return FSClose(file) == noErr && ok;
}

int main(void)
{
    Rect r;
    WindowPtr w;
    EventRecord e;
    Boolean saved;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();

    SetRect(&r, 60, 80, 520, 160);
    w = NewWindow(NULL, &r, "\pHold Test", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString("\pKeep the lid open. Do not touch anything until it beeps.");
    Run();
    saved = Save();
    MoveTo(16, 52);
    DrawString(saved ? "\pSaved: Hold Test, on the desktop. Click to quit." : "\pThe file could not be written. Click to quit.");
    SysBeep(10);
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
