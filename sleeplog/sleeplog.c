/* SleepLog: stays open over a real sleep and writes what the driver, the timer and the cursor did, without needing the
 * cursor. Log: "Sleep Log" on the desktop. Needs the driver of the same build.
 * Written with the help of Claude (Anthropic). */
#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Folders.h>
#include <Resources.h>
#include <Script.h>
#include <Gestalt.h>
#include <CodeFragments.h>
#include <NameRegistry.h>
#include <Devices.h>
#include <Sound.h>
#include <Retrace.h>
#include <MixedMode.h>
#include "../video/sleeptest.h"
#include "tp_shared.h"         /* from MacOS9-Trackpad, MIT */

static char gText[48000];
static long gUsed = 0;
static void Put(const char *s) { while (*s && gUsed < (long)sizeof(gText)) gText[gUsed++] = *s++; }
static void Bytes(const void *from, long n)     /* text, with anything else as dots */
{
    const unsigned char *p = from;
    char s[2];
    s[1] = 0;
    while (n-- > 0) { s[0] = *p >= 32 && *p < 127 ? (char)*p : '.'; p++; Put(s); }
}
static void Item(const char *what, UInt32 v)
{
    char s[9];
    int i;
    for (i = 0; i < 8; i++) s[i] = "0123456789ABCDEF"[(v >> (28 - 4 * i)) & 15];
    s[8] = 0;
    Put(what); Put(" "); Put(s); Put("\r");
}
static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pSleep Log", &spec);
    (void)FSpDelete(&spec);
    if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) != noErr || FSpOpenDF(&spec, fsWrPerm, &file) != noErr) return false;
    ok = FSWrite(file, &n, gText) == noErr;
    ok = FSClose(file) == noErr && ok;
    (void)FlushVol(NULL, vol);          /* a freeze must not take it away */
    return ok;
}


static OSErr Call(Boolean control, short code, void *record)
{
    CntrlParam pb;
    pb.ioCompletion = NULL;
    pb.ioNamePtr = NULL;
    pb.ioVRefNum = 0;
    pb.ioCRefNum = (**GetMainDevice()).gdRefNum;
    pb.csCode = code;
    BlockMoveData(&record, pb.csParam, sizeof(record));
    return control ? PBControlSync((ParmBlkPtr)&pb) : PBStatusSync((ParmBlkPtr)&pb);
}

static void Say(ConstStr255Param one, ConstStr255Param two)
{
    Rect r;
    SetRect(&r, 0, 0, 500, 80);
    EraseRect(&r);
    MoveTo(16, 30);
    DrawString(one);
    MoveTo(16, 52);
    DrawString(two);
}
static void Pause(UInt32 ticks)
{
    UInt32 until = TickCount() + ticks;
    EventRecord e;
    while (TickCount() < until) (void)WaitNextEvent(updateMask, &e, 5, NULL);
}
static void Beeps(int n) { while (n-- > 0) { SysBeep(10); Pause(40); } }

static SleepReport gReport;
static ConstStr255Param gVerdict = "\pClick or press a key to quit.";

static Boolean Look(void)
{
    int i;
    OSErr err = Call(false, kSleepReportCode, &gReport);
    Item("driver's report: error", (UInt32)(long)err);
    if (err != noErr) return false;
    Item("power handler: error", (UInt32)gReport.handlerError);
    Item("display handlers behind ours", (UInt32)gReport.behind);
    for (i = 0; i < gReport.behind && i < 4; i++) {
        int k;
        Item("  code", gReport.other[i].code);
        Item("    refCon", gReport.other[i].refCon);
        Item("    our display", gReport.other[i].ours);
        for (k = 0; k < 8; k++) Item("    ", gReport.other[i].words[k]);
    }
    Item("sleeps", gReport.sleeps);
    Item("wakes", gReport.wakes);
    Item("card lost its power", gReport.lost);
    Item("NEC lost its settings", gReport.usb.lost);
    Item("NEC set up again", gReport.usb.restored);
    Item("memory table: words", (UInt32)gReport.tableCount);
    for (i = 0; i < 8; i++) Item("  ", gReport.table[i]);
    Put("card's PCI settings\r");
    for (i = 0; i < 16; i++) Item("  ", gReport.config[i]);
    Item("power handlers", (UInt32)gReport.usb.handlers);
    for (i = 0; i < gReport.usb.handlers && i < 32; i++) {
        Bytes(gReport.usb.entry[i].type, 15);
        Item("  id", gReport.usb.entry[i].id);
        Item("    flags", gReport.usb.entry[i].flags);
        Item("    priority", gReport.usb.entry[i].priority);
    }
    Item("USB controllers", (UInt32)gReport.usb.controllers);
    Item("  with a clock that stops", (UInt32)gReport.usb.clockCleared);
    Item("  with that already undone", (UInt32)gReport.usb.clockWasClear);
    Item("  NEC", (UInt32)gReport.usb.wrapped);
    return gReport.tableCount >= 2;
}

static Boolean Stop(UInt32 ticks)              /* waits; true if a key was pressed */
{
    UInt32 until = TickCount() + ticks;
    EventRecord e;
    while (TickCount() < until)
        if (WaitNextEvent(keyDownMask | updateMask | mDownMask, &e, 5, NULL) && e.what == keyDown) return true;
    return false;
}

static void Hex(const volatile UInt8 *p, int n)
{
    char s[3];
    s[2] = 0;
    while (n-- > 0) { s[0] = "0123456789ABCDEF"[*p >> 4]; s[1] = "0123456789ABCDEF"[*p & 15]; p++; Put(s); }
    Put("\r");
}

/* What the trackpad really sends: the last report and the driver's state. */
static void Pad(void)
{
    long value = 0;
    const TpBlock *b;
    if (Gestalt(kTpSelector, &value) != noErr || ((const TpBlock *)value)->magic != kTpMagic) { Put("  no Trackpad Driver\r"); return; }
    b = (const TpBlock *)value;
    Item("  pad stage", b->stage);
    Item("  pad reports", b->reads);
    Item("  pad read errors", b->readErrors);
    Item("  pad last error", (UInt32)b->lastErr);
    Item("  pad error stage", b->errStage);
    Item("  pad length", b->lastLen);
    Item("  pad fingers", b->fingers);
    Item("  pad loads", b->inits);
    Item("  pad sleeps", b->sleeps);
    Item("  pad wakes", b->wakes);
    Item("  pad restarts", b->restarts);
    Item("  pad short reports", b->shortReports);
    Item("  pad cursor device", (UInt32)b->cursor);
    Put("  pad mode before "); Hex(b->modeBefore, 8);
    Put("  pad mode after  "); Hex(b->modeAfter, 8);
    Put("  pad report "); Hex(b->last, kTpReportLen);
}

/* The cursor moves in a routine (JCrsrTask, 0x8EE) that the ROM calls from the frame interrupt of one display only: the
 * one whose queue is at 0xD10. Its count of frames is at +10. Clicks do not need any of it. */
#define Low4(a) (*(volatile UInt32 *)(a))
static UInt32 gQueue, gTask;
static short MainSlot(void)
{
    AuxDCEHandle d = (AuxDCEHandle)GetDCtlEntry((**GetMainDevice()).gdRefNum);
    return d ? (short)(**d).dCtlSlot : -1;
}
static void Frames(void)
{
    UInt32 queue = Low4(0xD10);
    Item("  main display's queue", queue);
    if (queue >= 0x100 && queue < 0x40000000 && !(queue & 1)) Item("  its frames", Low4(queue + 10));
    if (gQueue && gQueue != queue) Item("  frames of the queue before", Low4(gQueue + 10));
    Item("  cursor task", Low4(0x8EE));
    Item("  main slot", (UInt32)(long)MainSlot());
}

/* Three repairs, one at a time, each only while the cursor still stands where it woke. */
static void Repair(int i, UInt32 still)
{
    if (Low4(0x828) != still) return;
    if (i == 8 && (Low4(0xD10) != gQueue || Low4(0x8EE) != gTask)) {
        Put("REPAIR 1: queue and task as before the sleep\r");
        Low4(0x8EE) = gTask;
        Low4(0xD10) = gQueue;
    } else if (i == 13 && MainSlot() >= 0) {
        Put("REPAIR 2: AttachVBL\r");
        Item("  error", (UInt32)(long)AttachVBL(MainSlot()));
    } else if (i >= 18 && Low4(0x8EE)) {
        Put("REPAIR 3: the cursor task called by hand\r");
        (void)CallUniversalProc((UniversalProcPtr)Low4(0x8EE), kPascalStackBased);
    }
}

static void Sample(void)
{
    Item("ticks", TickCount());
    Frames();
    Pad();
    if (Call(false, kSleepReportCode, &gReport) != noErr) { Put("  no answer\r"); return; }
    Item("  frames", gReport.frames);
    Item("  frame interrupts on", gReport.interrupts);
    Item("  timer: error", gReport.timerError);
    Item("  timer: started again", gReport.revived);
    Item("  frame interrupts were off", gReport.offAtWake);
    Item("  cursor MTemp", *(volatile UInt32 *)0x828);
    Item("  cursor RawMouse", *(volatile UInt32 *)0x82C);
    Item("  cursor Mouse", *(volatile UInt32 *)0x830);
    Item("  cursor vis busy new couple", *(volatile UInt32 *)0x8CC);
    Item("  cursor state", *(volatile UInt16 *)0x8D0);
}

static Boolean Run(void)
{
    UInt32 sleeps, still;
    int i;
    if (!Look()) { Put("not the right driver\r"); return Save(); }
    Put("\rbefore\r");
    Sample();
    (void)Stop(60);
    Sample();
    (void)Save();
    sleeps = gReport.sleeps;
    gQueue = Low4(0xD10);
    gTask = Low4(0x8EE);
    Say("\pReady. Leave this open and choose Special > Sleep.", "\pA key ends it.");
    do {
        if (Stop(60)) { Put("\rended by a key\r"); return Save(); }
    } while (Call(false, kSleepReportCode, &gReport) != noErr || gReport.sleeps == sleeps || gReport.wakes != gReport.sleeps);
    Say("\pAwake. Keep moving the cursor for 30 seconds.", "\pTwo beeps when it is over.");
    Put("\rafter\r");
    still = Low4(0x828);
    for (i = 0; i < 26; i++) {
        Repair(i, still);
        Sample();
        if (i == 2 || i == 7 || i == 12 || i == 17) (void)Save();       /* before each repair */
        (void)Stop(60);
    }
    (void)Look();
    Beeps(2);
    return Save();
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

    SetRect(&r, 60, 80, 560, 160);
    w = NewWindow(NULL, &r, "\pSleep Log", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    saved = Run();
    Say(saved ? "\pSaved: Sleep Log, on the desktop." : "\pThe file could not be written.", gVerdict);
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
