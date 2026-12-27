/* WakeTest: can our video driver put the Radeon to sleep and start it again? The Mac itself stays awake and the CPU
 * plugin is not needed. First the panel alone goes off and on; then the chip is started from nothing, as after a loss of
 * power. The log is on the disk before each step. Log: "Wake Test" on the desktop. Needs the driver of the same build.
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
#include "../video/sleeptest.h"
#include "../sleepsupport/sleepsupport.h"

static char gText[16000];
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
    (void)FSMakeFSSpec(vol, dir, "\pWake Test", &spec);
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
static UsbWakeReport gUsb;

static void Support(void)
{
    long value = 0;
    const SupportStatus *s;
    if (Gestalt(kSupportSelector, &value) != noErr || (s = (const SupportStatus *)value)->magic != kSupportMagic) { Put("Sleep Support is not there\r"); return; }
    Put("Sleep Support on "); Put(s->model); Put("\r");
    Item("  state (64 is ready)", (UInt32)s->state);
    Item("  plugin", s->plugin);
    Item("  its code", s->pluginCode);
    Item("  words changed", (UInt32)s->words);
    Item("  our screen driver", (UInt32)s->ourDrivers);
    Item("  generic screen drivers", (UInt32)s->genericDrivers);
    Item("    times open", (UInt32)s->genericOpen);
    Item("  hold before", s->holdBefore);
    Item("  hold after", s->holdAfter);
    Item("  hold now", *(volatile UInt32 *)(*(volatile UInt32 *)0xD18 + 0x538));
    Item("  Ethernet", (UInt32)s->ethernet);
    {
        int k;
        for (k = 0; k < 4 && s->ethernetAt[k]; k++) {
            Item("    copy at", s->ethernetAt[k]);
            Item("      its wait (2C1F0032 is short)", *(volatile UInt32 *)(s->ethernetAt[k] + 0x252C));
        }
    }
    Item("  asked", s->requests);
    Item("  slept", s->demands);
    Item("  woke", s->wakes);
    Item("  its memory", s->here);
    Item("  system heap from", s->zoneFrom);
    Item("  system heap to", s->zoneTo);
    if (s->usb) s->usb(false, &gUsb);
}
static SleepCycle gCycle;
static ConstStr255Param gVerdict = "\pNOT ready for sleep.";

static Boolean Look(void)
{
    int i;
    OSErr err = Call(false, kSleepReportCode, &gReport);
    Item("driver's report: error", (UInt32)(long)err);
    Support();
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
    Item("NEC lost its settings", gUsb.lost);
    Item("NEC set up again", gUsb.restored);
    Item("memory table: words", (UInt32)gReport.tableCount);
    for (i = 0; i < 8; i++) Item("  ", gReport.table[i]);
    Put("card's PCI settings\r");
    for (i = 0; i < 16; i++) Item("  ", gReport.config[i]);
    Item("power handlers", (UInt32)gUsb.handlers);
    for (i = 0; i < gUsb.handlers && i < 32; i++) {
        Bytes(gUsb.entry[i].type, 15);
        Item("  id", gUsb.entry[i].id);
        Item("    flags", gUsb.entry[i].flags);
        Item("    priority", gUsb.entry[i].priority);
    }
    Item("USB controllers", (UInt32)gUsb.controllers);
    Item("  with a clock that stops", (UInt32)gUsb.clockCleared);
    Item("  with that already undone", (UInt32)gUsb.clockWasClear);
    Item("  NEC", (UInt32)gUsb.wrapped);
    return gReport.tableCount >= 2;
}

static Boolean Cycle(Boolean restart)
{
    int i;
    OSErr err;
    UInt32 start;
    Put(restart ? "\r2: start from nothing\r" : "\r1: panel off and on\r");
    (void)Save();
    HideCursor();
    gCycle.restart = restart;
    start = TickCount();
    err = Call(true, kSleepCycleCode, &gCycle);
    ShowCursor();
    Item("error", (UInt32)(long)err);
    Item("ticks", TickCount() - start);
    Item("came back", gCycle.woke);
    Item("picture kept", gCycle.pictureKept);
    Item("PCI settings read", gCycle.configRead);
    Item("PCI settings written", gCycle.configWritten);
    Item("registers that differ", (UInt32)gCycle.different);
    for (i = 0; i < gCycle.different && i < kDifferences; i++) {
        Item("  at", gCycle.first[i].where);
        Item("    was", gCycle.first[i].was);
        Item("    now", gCycle.first[i].now);
    }
    (void)Save();
    return err == noErr && gCycle.woke;
}

static Boolean Run(void)
{
    if (!Look()) { Put("not the right driver: nothing was tried\r"); return Save(); }
    (void)Save();
    Say("\pTest 1: the screen goes dark for a moment.", "\pTwo beeps when it is over.");
    Beeps(1);
    if (!Cycle(false)) { Beeps(2); gVerdict = "\pNOT ready for sleep: test 1 failed."; return Save(); }
    Beeps(2);
    Say("\pTest 2, in 8 seconds: the video chip starts again.", "\pThree beeps when it is over. Dark for a minute? Restart.");
    Pause(480);
    if (Cycle(true) && gReport.handlerError == noErr && gUsb.wrapped == 2) gVerdict = "\pREADY for a real sleep.";
    Beeps(3);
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
    w = NewWindow(NULL, &r, "\pWake Test", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    saved = Run();
    Say(saved ? "\pSaved: Wake Test, on the desktop." : "\pThe file could not be written.", gVerdict);
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
