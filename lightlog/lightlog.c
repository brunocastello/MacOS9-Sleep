/* LightLog: what happens to the panel's light when the iBook loses the power adapter? Once a second for a minute it
 * notes the light's registers, what the ROM's light driver believes, and the battery. It changes nothing. Beeps ask
 * for the adapter to be unplugged, for the brightness keys, and for the adapter again. The log is saved at each beep.
 * Log: "Light Log" on the desktop. Written with the help of Claude (Anthropic). */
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
#include "../video/diag.h"

#define LVDS_GEN_CNTL   0x02D0
#define LVDS_PLL_CNTL   0x02D4
#define CRTC_EXT_CNTL   0x0054
#define kSeconds        60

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

static OSErr ReadStatus(short refNum, short code, void *in, long size, short *a, short *b)
{
    CntrlParam pb;
    OSErr err;
    pb.ioCompletion = NULL;
    pb.ioNamePtr = NULL;
    pb.ioVRefNum = 0;
    pb.ioCRefNum = refNum;
    pb.csCode = code;
    pb.csParam[0] = pb.csParam[1] = 0;
    if (in) BlockMoveData(in, pb.csParam, size);
    err = PBStatusSync((ParmBlkPtr)&pb);
    if (a) *a = pb.csParam[0];
    if (b) *b = pb.csParam[1];
    return err;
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


typedef OSErr (*BatteryProc)(short battery, UInt8 *info);       /* flags, warning, reserved, level */
static BatteryProc Battery(void)
{
    CFragConnectionID id;
    Ptr start, symbol;
    Str255 message;
    CFragSymbolClass kind;
    OSErr err = GetSharedLibrary("\pPowerMgrLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, message);
    if (err == noErr) err = FindSymbol(id, "\pGetScaledBatteryInfo", &symbol, &kind);
    Item("GetScaledBatteryInfo: error", (UInt32)(long)err);
    return err == noErr ? (BatteryProc)symbol : NULL;
}

static Boolean Save(void);
static void Say(ConstStr255Param text)
{
    Rect r;
    SetRect(&r, 0, 0, 460, 80);
    EraseRect(&r);
    MoveTo(16, 30);
    DrawString(text);
    SysBeep(10);
}

static void Run(void)
{
    UInt32 start;
    int i;
    short light = 0, a, b;
    OSErr err;
    BatteryProc battery = Battery();

    (void)FindCard();
    err = OpenDriver("\p.Backlight", &light);
    Item("light driver: error", (UInt32)(long)err);
    Item("  number", (UInt32)(long)light);
    Put("\rtime     LVDS     LVDSPLL  CRTCEXT  asleep   held     battery  step     state    level\r");
    start = TickCount();
    for (i = 0; i <= kSeconds; i++) {
        EventRecord e;
        while (TickCount() < start + (UInt32)i * 60) (void)WaitNextEvent(updateMask, &e, 10, NULL);
        if (i == 5) { Put("-- unplug\r"); Say("\pUNPLUG the power adapter now. Wait for the next beep."); }
        if (i == 25) { Put("-- keys\r"); Say("\pPress F1 and F2 (with fn) a few times."); (void)Save(); }
        if (i == 42) { Put("-- plug\r"); Say("\pPLUG the power adapter in again."); (void)Save(); }
        Hex(TickCount() - start);
        if (gRegs) { Hex(Reg(LVDS_GEN_CNTL)); Hex(Reg(LVDS_PLL_CNTL)); Hex(Reg(CRTC_EXT_CNTL)); }
        if (PM()) { Hex(B(0x129)); Hex(L(0x538)); }
        if (battery) {
            UInt8 info[8];
            UInt32 v;
            (void)(*battery)(1, info);
            v = ((UInt32)info[0] << 24) | ((UInt32)info[1] << 16) | ((UInt32)info[2] << 8) | info[3];
            Hex(v);
        }
        if (err == noErr) {
            (void)ReadStatus(light, 0x5301, NULL, 0, &a, NULL); Hex((UInt32)(long)a);
            (void)ReadStatus(light, 0x530A, NULL, 0, &a, NULL); Hex((UInt32)(long)a);
            (void)ReadStatus(light, 0x530B, NULL, 0, &b, NULL); Hex((UInt32)(long)b);
        }
        Put("\r");
    }
    Put("\r");
    Requests();
}

static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pLight Log", &spec);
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
    w = NewWindow(NULL, &r, "\pLight Log", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString("\pKeep the lid open. Wait for the beep.");
    Run();
    saved = Save();
    { Rect all; SetRect(&all, 0, 0, 460, 80); EraseRect(&all); }
    MoveTo(16, 52);
    DrawString(saved ? "\pSaved: Light Log, on the desktop. Click to quit." : "\pThe file could not be written. Click to quit.");
    SysBeep(10);
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
