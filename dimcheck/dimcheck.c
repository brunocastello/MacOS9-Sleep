/* DimCheck: why does the display not go to sleep? Leave the Mac alone for two and a half minutes: every 5 s it
 * notes the Power Manager's own display timer (only read, never written). Then it asks the video driver itself
 * to turn the light off for 3 s and on again, and lists what Mac OS asked of the driver. Nothing sleeps.
 * Log: "Dim Check" on the desktop, written at the end. Written with the help of Claude (Anthropic).
 * Offsets in the Power Manager's globals: from NativePowerMgrLib of this Mac's ROM (docs/FINDINGS.md). */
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
#include "../video/diag.h"

#define LVDS_GEN_CNTL   0x02D0
#define kEvery          (5 * 60)
#define kSamples        30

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

static Diag gDiag;
static void Requests(void)
{
    void *to = &gDiag;
    CntrlParam pb;
    long i, first;
    OSErr err;
    pb.ioCompletion = NULL;                 /* Status() would not pass the address in */
    pb.ioNamePtr = NULL;
    pb.ioVRefNum = 0;
    pb.ioCRefNum = (**GetMainDevice()).gdRefNum;
    pb.csCode = kDiagCode;
    BlockMoveData(&to, pb.csParam, sizeof(to));
    err = PBStatusSync((ParmBlkPtr)&pb);
    Item("driver's record: error", (UInt32)(long)err);
    if (err != noErr) return;
    Item("requests", (UInt32)gDiag.calls);
    first = gDiag.calls > kDiagSlots ? gDiag.calls - kDiagSlots : 0;
    for (i = first; i < gDiag.calls; i++) {
        const DiagRecord *d = &gDiag.record[i % kDiagSlots];
        Hex((UInt32)i); Hex((UInt32)d->code); Hex((UInt32)d->a); Hex((UInt32)d->b);
        Put("\r");
    }
}

static void Wait(UInt32 until)
{
    EventRecord e;
    while (TickCount() < until) (void)WaitNextEvent(updateMask, &e, 30, NULL);
}

static void Run(void)
{
    UInt32 start;
    int i;
    VDSyncInfoRec sync;
    unsigned long t;

    (void)FindCard();
    Item("globals", (UInt32)PM());
    if (PM()) {
        Item("112", L(0x112)); Item("344", L(0x344)); Item("34C", L(0x34C));
        Item("sleep timeout", B(0)); Item("2E7", B(0x2E7)); Item("310", B(0x310)); Item("311", B(0x311));
        Item("468", L(0x468)); Item("537", B(0x537));
    }
    Put("\rtime     display  any      timeout  held     disabled asleep   light\r");
    start = TickCount();
    for (i = 0; i <= kSamples; i++) {
        Wait(start + (UInt32)i * kEvery);
        Sample(start);
    }
    Put("\r");
    sync.csMode = 7; sync.csFlags = 7;
    Item("sync off: error", (UInt32)(long)Ask(cscSetSync, &sync));
    if (gRegs) Item("light", Reg(LVDS_GEN_CNTL));
    Delay(3 * 60, &t);
    sync.csMode = 0; sync.csFlags = 7;
    Item("sync on: error", (UInt32)(long)Ask(cscSetSync, &sync));
    if (gRegs) Item("light", Reg(LVDS_GEN_CNTL));
    Requests();
}

static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pDim Check", &spec);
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
    w = NewWindow(NULL, &r, "\pDim Check", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString("\pDo not touch anything for two and a half minutes.");
    Run();
    saved = Save();
    MoveTo(16, 52);
    DrawString(saved ? "\pSaved: Dim Check, on the desktop. Click to quit." : "\pThe file could not be written. Click to quit.");
    SysBeep(10);
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
