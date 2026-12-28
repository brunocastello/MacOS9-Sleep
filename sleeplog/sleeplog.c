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
#include <CursorDevices.h>
#include <DriverServices.h>
#include <Power.h>
#include <Processes.h>
#include <Timer.h>
#include <Memory.h>
#include "../sleepsupport/sleepsupport.h"
#include "tp_shared.h"         /* from MacOS9-Trackpad, MIT */

static char gText[120000];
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

static DriverReport gReport;
static DisplayReport gDisplay;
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
    Item("  lid watched", (UInt32)s->lid);
    Item("  lid closed at the last sleep", s->lidClosed);
    Item("  put to sleep again under a closed lid, since startup", s->again);
    Item("  error of that", (UInt32)s->againError);
    Item("  USB kept from waking it, last sleep", s->quiet);
    Item("  lid closed at the last wake", s->lidAtWake);
    Item("  the Power Manager asks us about it", (UInt32)s->lidHook);
    Item("  kept from a second sleep within a wake", s->kept);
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
    if (s->display) s->display(&gDisplay);
}
static ConstStr255Param gVerdict = "\pClick or press a key to quit.";

static Boolean Look(void)
{
    int i;
    OSErr err = Call(false, kSleepReportCode, &gReport);
    Item("driver's report: error", (UInt32)(long)err);
    Support();
    if (err != noErr) return false;
    Item("driver left the card", gReport.leaves);
    Item("driver came back", gReport.returns);
    Item("power handler: error", (UInt32)gDisplay.handlerError);
    Item("display handlers behind ours", (UInt32)gDisplay.handlers);
    Item("sleeps", gDisplay.sleeps);
    Item("wakes", gDisplay.wakes);
    Item("card lost its power", gDisplay.lost);
    Item("card not started again", gDisplay.waiting);
    Item("NEC lost its settings", gUsb.lost);
    Item("NEC set up again", gUsb.restored);
    Item("card's PCI settings written back", gDisplay.configWritten);
    for (i = 0; i < 16; i++) Item("  ", gDisplay.config[i]);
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
    {
        const UsbWakeSeen *s = &gUsb.seen;
        int k;
        Put("USB, last sleep\r");
        Item("  CPU hook", (UInt32)s->cpuHook);
        Item("  FCR3 going to sleep", s->fcr3Before);
        Item("  FCR3 at wake", s->fcr3After);
        Item("  Intrepid control", s->ownControl);
        Item("  Intrepid status at wake", s->ownStatus);
        for (k = 0; k < 2; k++) { Item("  Intrepid port before", s->ownBefore[k]); Item("    after", s->ownAfter[k]); }
        for (i = 0; i < 2; i++) {
            Item("  NEC power word at wake", s->nec[i].power);
            Item("    status at wake", s->nec[i].status);
            for (k = 0; k < 4; k++) { Item("    port before", s->nec[i].before[k]); Item("      after", s->nec[i].after[k]); }
        }
    }
    return true;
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

/* The ROM's own cursor records (MainCode 0x8992, 0x854e). ExpandMem + 0x1E0 leads to: +0 the list of devices, +4 the
 * cursor. A device: +0 next, +4 its cursor, +0x6C acceleration table, +0x70..0x84 movement not applied yet.
 * The cursor: +8 and +0xC the exact position, +0x10 the point, +0x14 "ignore what the devices moved". */
#define Low4(a) (*(volatile UInt32 *)(a))
static Boolean Good(UInt32 a) { return a >= 0x100 && a < 0x40000000 && !(a & 1); }
static void Dump(const char *what, UInt32 a, int n)
{
    Item(what, a);
    if (!Good(a)) return;
    for (; n > 0; n -= 32, a += 32) { Put("    "); Hex((const volatile UInt8 *)a, n < 32 ? n : 32); }
}
static void Records(void)
{
    UInt32 g = Low4(0x2B6), d;
    GDHandle gd;
    int i;
    g = Good(g) ? Low4(g + 0x1E0) : 0;
    Dump("  cursor globals", g, 0x30);
    if (!Good(g)) return;
    Dump("  cursor record", Low4(g + 4), 0x20);
    for (d = Low4(g), i = 0; Good(d) && i < 6; d = Low4(d), i++) {
        Dump("  device", d, 0x88);
        Dump("    acceleration", Low4(d + 0x6C), 0x40);
    }
    Dump("  low memory", 0x828, 0x20);
    Dump("  low memory", 0x8CC, 0x26);
    if (Good(Low4(0x2054))) Item("  placement routine", Low4(Low4(0x2054) + 0x390));
    for (gd = GetDeviceList(), i = 0; gd && i < 4; gd = GetNextDevice(gd), i++) {
        Item("  display flags", (UInt32)(unsigned short)(**gd).gdFlags);
        Put("    rectangle "); Hex((const volatile UInt8 *)&(**gd).gdRect, 8);
    }
}

static void Sample(void)
{
    Item("ticks", TickCount());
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

/* ---- how long the way back takes ----
 * Each power handler is timed, but for the USB and display ones: the driver tells its own handlers by their address.
 * What they take is the gap between the others. They go back in place before this program ends. */
typedef OSStatus (*PowerProc)(UInt32 message, void *param, UInt32 refCon, RegEntryID *node);
#define kTimed 24
static struct { UInt32 entry; PowerProc original; AbsoluteTime from, to; short woke; } gTimed[kTimed];
static int gTimedCount;
static AbsoluteTime gFirst;
static volatile short gWoke;

static UInt32 Since(AbsoluteTime from, AbsoluteTime to)         /* ms */
{
    Duration d = AbsoluteDeltaToDuration(to, from);
    return d < 0 ? (UInt32)-d / 1000 : (UInt32)d;
}
static void Number(const char *what, UInt32 v)
{
    char s[12];
    int i = 11;
    s[i] = 0;
    do s[--i] = (char)('0' + v % 10); while ((v /= 10) != 0);
    Put(what); Put(" "); Put(s + i);
}
/* What the Mac is busy with until the programs run again: a Time Manager task looks at the stack it interrupted, four
 * times a second. The return addresses in it are found later, on another Mac, with the code around them from here.
 * That stack is the interrupts' own; the registers of what was interrupted are in it, and its stack is taken too. */
#define kPhotos 120
#define kTopWords 300
#define kPhotoWords 1100
#define kPlaces 1500
#define kPages 256
#define kPlaceBytes 48
typedef struct { UInt32 ms, sp, pc, lr, r1, r2; char program[8]; UInt32 stack[kPhotoWords]; } Photo;
typedef struct { UInt32 at; UInt8 code[kPlaceBytes]; } Place;
static Photo *gPhoto;
static volatile long gPhotoCount;
static volatile Boolean gPhotoStop;
static TMTask gCamera;

static pascal void Camera(TMTaskPtr task)
{
    UInt32 sp, k;
    __asm__ volatile("mr %0,1" : "=r"(sp));
    if (gPhotoStop) return;
    if (gWoke && gPhotoCount < kPhotos) {
        Photo *p = &gPhoto[gPhotoCount];
        p->ms = Since(gFirst, UpTime());
        p->sp = sp;
        for (k = 0; k < 8; k++) p->program[k] = *(const char *)(0x910 + k);
        for (k = 0; k < kTopWords; k++) p->stack[k] = Low4(sp + 4 * k);
        for (; k < kPhotoWords; k++) p->stack[k] = 0;
        p->pc = p->lr = p->r1 = p->r2 = 0;
        /* The 64-bit register block: 000C6000, CR, and so on; LR, PC, R1 and R2 at these places behind it. */
        for (k = 0; k < kTopWords - 16; k++)
            if (p->stack[k] == 0x000C6000) {
                p->lr = p->stack[k + 5]; p->pc = p->stack[k + 9]; p->r1 = p->stack[k + 13]; p->r2 = p->stack[k + 15];
                break;
            }
        if (p->r1) {
            /* Only what lies between frames that are there, or below the end of the program's stack, is sure to be memory. */
            UInt32 end = p->r1, base = Low4(0x908), next, f;
            if ((end & 7) == 0 && (end < Low4(0x108) || end >= 0x50000000) && end < 0x68000000) {
                if (end < base && base - end < 0x40000) end = base;
                else for (f = 0; f < 40; f++) {
                    next = Low4(end);
                    if ((next & 3) || next <= end || next - end > 0x2000) break;
                    end = next;
                }
                if (p->r1 < Low4(0x108) - 0x4000 && end < p->r1 + 4 * (kPhotoWords - kTopWords)) end = p->r1 + 4 * (kPhotoWords - kTopWords);
                for (k = 0; k < kPhotoWords - kTopWords && p->r1 + 4 * k < end; k++) p->stack[kTopWords + k] = Low4(p->r1 + 4 * k);
            }
        }
        gPhotoCount++;
    }
    PrimeTime((QElemPtr)task, 250);
}
static void StartCamera(void)
{
    gPhoto = (Photo *)NewPtr(sizeof(Photo) * kPhotos);
    if (!gPhoto) return;
    gCamera.tmAddr = NewTimerUPP(Camera);
    InsTime((QElemPtr)&gCamera);
    PrimeTime((QElemPtr)&gCamera, 250);
}
static void StopCamera(void)
{
    if (!gPhoto || gPhotoStop) return;
    gPhotoStop = true;
    RmvTime((QElemPtr)&gCamera);
}
/* A word of the stack that points behind a call, PowerPC or 68K. */
static Boolean IsReturn(UInt32 a)
{
    UInt32 w;
    if ((a & 1) || a < 0x4000 || (a >= Low4(0x108) - 64 && a < 0xFFC00000) || a >= 0xFFFFFF00) return false;
    if (!(a & 3)) {
        w = Low4(a - 4);
        if ((w >> 26) == 18 && (w & 1)) return true;                    /* bl */
        if (w == 0x4E800421 || w == 0x4E800021) return true;            /* bctrl, blrl */
        w = Low4(a);
        if (w == 0x80410014) return true;                               /* the reload after a call through glue */
    }
    w = *(volatile UInt16 *)(a - 2);
    if ((w & 0xFFF8) == 0x4E90 || ((w & 0xFF00) == 0x6100 && (w & 0xFF)) || ((w & 0xF000) == 0xA000)) return true;
    w = *(volatile UInt16 *)(a - 4);
    if (w == 0x6100 || (w & 0xFFF8) == 0x4EA8 || w == 0x4EBA || w == 0x4EBB) return true;
    return *(volatile UInt16 *)(a - 6) == 0x4EB9;
}
static void SavePhotos(void)
{
    static Place *places;
    static UInt32 pages[kPages];
    long count = 0, i, k, j, n, pageCount = 0;
    short vol, file;
    long dir;
    FSSpec spec;
    UInt32 head[4];
    if (!gPhoto) return;
    places = (Place *)NewPtr(sizeof(Place) * kPlaces);
    if (places)
        for (i = 0; i < gPhotoCount; i++)
            for (k = 0; k < kPhotoWords && count < kPlaces; k++) {
                UInt32 a = gPhoto[i].stack[k];
                if (!IsReturn(a)) continue;
                for (j = 0; j < count && places[j].at != a; j++) {}
                if (j < count) continue;
                places[count].at = a;
                for (j = 0; j < kPlaceBytes; j++) places[count].code[j] = *(volatile UInt8 *)(a - 32 + j);
                count++;
            }
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return;
    (void)FSMakeFSSpec(vol, dir, "\pSleep Photos", &spec);
    (void)FSpDelete(&spec);
    if (FSpCreate(&spec, 'SlpG', 'phot', smSystemScript) != noErr || FSpOpenDF(&spec, fsWrPerm, &file) != noErr) return;
    head[0] = 'PHO2'; head[1] = (UInt32)gPhotoCount; head[2] = kPhotoWords; head[3] = (UInt32)count;
    n = sizeof(head);
    (void)FSWrite(file, &n, head);
    n = sizeof(Photo) * gPhotoCount;
    (void)FSWrite(file, &n, gPhoto);
    n = sizeof(Place) * count;
    if (places) (void)FSWrite(file, &n, places);
    /* Whole pages of the code in RAM: the names in it tell whose it is. */
    for (i = 0; places && i < count; i++)
        for (k = 0; k < 2 && pageCount < kPages; k++) {
            UInt32 page = (places[i].at & ~4095UL) + 4096 * k;
            if (page < 0x4000 || page + 4096 > Low4(0x108)) continue;
            for (j = 0; j < pageCount && pages[j] != page; j++) {}
            if (j == pageCount) pages[pageCount++] = page;
        }
    for (i = 0; i < pageCount; i++) {
        n = 4;
        (void)FSWrite(file, &n, &pages[i]);
        n = 4096;
        (void)FSWrite(file, &n, (const void *)pages[i]);
    }
    (void)FSClose(file);
    (void)FlushVol(NULL, vol);
    Number("photos", (UInt32)gPhotoCount); Number(" places", (UInt32)count); Put("\r");
}

/* The names of what is installed, to know whose code the photos may show. */
static void Folder(OSType which, const char *title)
{
    short vol, i;
    long dir;
    CInfoPBRec pb;
    Str255 name;
    char text[72];
    Put(title); Put("\r");
    if (FindFolder(kOnSystemDisk, which, kDontCreateFolder, &vol, &dir) != noErr) return;
    for (i = 1; i < 400; i++) {
        short k, n;
        pb.hFileInfo.ioCompletion = NULL;
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vol;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) break;
        n = name[0] > 63 ? 63 : name[0];
        for (k = 0; k < n; k++) text[k] = (char)name[k + 1];
        text[n] = 0;
        Put("  "); Put(text); Put("\r");
    }
}

static OSStatus Timed(UInt32 message, void *param, UInt32 refCon, RegEntryID *node)
{
    OSStatus err;
    int i;
    for (i = 0; i < gTimedCount && gTimed[i].entry != (UInt32)node - 0x14; i++) {}
    if (i == gTimedCount) return kPowerMgtMessageNotHandled;
    if (message == kSleepWakeUp) {
        gTimed[i].from = UpTime();
        if (!gWoke) { gFirst = gTimed[i].from; gWoke = 1; }
    }
    err = gTimed[i].original(message, param, refCon, node);
    if (message == kSleepWakeUp) { gTimed[i].to = UpTime(); gTimed[i].woke = 1; }
    return err;
}
static UInt32 FirstHandler(void)
{
    UInt32 g = Low4(0xD18);
    return Good(g) ? Low4(g + 0x308) : 0;
}
static void TimeThem(void)
{
    UInt32 e, proc;
    int n;
    for (e = FirstHandler(), n = 0; Good(e) && n < 64 && gTimedCount < kTimed; e = Low4(e), n++) {
        const char *type = (const char *)(e + 0x28);
        proc = Low4(e + 4);
        if ((type[0] == 'u' && type[1] == 's' && type[2] == 'b' && !type[3]) || (type[0] == 'd' && type[1] == 'i' && type[2] == 's')) continue;
        if (!Good(proc) || (proc & 3) || (Low4(proc) & 3) || (!Good(Low4(proc)) && Low4(proc) < 0xFFC00000)) continue;
        gTimed[gTimedCount].entry = e;
        gTimed[gTimedCount].original = (PowerProc)proc;
        gTimed[gTimedCount].woke = 0;
        gTimedCount++;
        Low4(e + 4) = (UInt32)Timed;
    }
}
static void LeaveThem(void)
{
    UInt32 e;
    int i, n;
    for (e = FirstHandler(), n = 0; Good(e) && n < 64; e = Low4(e), n++)
        for (i = 0; i < gTimedCount; i++)
            if (gTimed[i].entry == e && Low4(e + 4) == (UInt32)Timed) Low4(e + 4) = (UInt32)gTimed[i].original;
}

/* A read that no cache of the Mac's answers. */
static short gDiskFile;
static UInt32 DiskRead(OSErr *err)
{
    static char block[512];
    static long at = 0x40000;
    ParamBlockRec pb;
    AbsoluteTime from;
    if (!gDiskFile) {
        short vol;
        long dir;
        FSSpec spec;
        *err = FindFolder(kOnSystemDisk, kSystemFolderType, kDontCreateFolder, &vol, &dir);
        if (*err == noErr) *err = FSMakeFSSpec(vol, dir, "\pMac OS ROM", &spec);
        if (*err == noErr) *err = FSpOpenDF(&spec, fsRdPerm, &gDiskFile);
        if (*err != noErr) { gDiskFile = 0; return 0; }
    }
    at += 0x50000;
    pb.ioParam.ioCompletion = NULL;
    pb.ioParam.ioRefNum = gDiskFile;
    pb.ioParam.ioBuffer = block;
    pb.ioParam.ioReqCount = sizeof(block);
    pb.ioParam.ioPosMode = fsFromStart | 0x20;
    pb.ioParam.ioPosOffset = at;
    from = UpTime();
    *err = PBReadSync(&pb);
    return Since(from, UpTime());
}

/* The time each program had, in ticks. */
static void Programs(void)
{
    ProcessSerialNumber psn = { 0, kNoProcess };
    ProcessInfoRec info;
    Str63 name;
    while (GetNextProcess(&psn) == noErr) {
        name[0] = 0;
        info.processInfoLength = sizeof(info);
        info.processName = name;
        info.processAppSpec = NULL;
        if (GetProcessInformation(&psn, &info) != noErr) continue;
        Put("  "); Bytes(name + 1, name[0]); Number(":", info.processActiveTime); Put("\r");
    }
}

#define kGaps 60
static void Comeback(void)
{
    static struct { UInt32 at, length; } gap[kGaps];
    AbsoluteTime last = UpTime(), now;
    UInt32 loop = Since(gFirst, last), read, readAt, later;
    OSErr err, err2;
    EventRecord e;
    int gaps = 0, i;
    readAt = loop;
    Put("programs' time at the first turn, ticks\r");
    Programs();
    last = UpTime();
    read = DiskRead(&err);
    last = UpTime();
    do {
        (void)WaitNextEvent(updateMask, &e, 1, NULL);
        now = UpTime();
        if (Since(last, now) > 100 && gaps < kGaps) { gap[gaps].at = Since(gFirst, last); gap[gaps++].length = Since(last, now); }
        last = now;
    } while (Since(gFirst, now) < loop + 12000);
    later = DiskRead(&err2);
    Put("programs' time 12 s later\r");
    Programs();
    Put("the way back, ms from the first power handler\r");
    for (i = 0; i < gTimedCount; i++) {
        Put("  "); Bytes((const char *)gTimed[i].entry + 0x28, 13);
        if (gTimed[i].woke) { Number(" at", Since(gFirst, gTimed[i].from)); Number(" for", Since(gTimed[i].from, gTimed[i].to)); }
        else Put(" not called");
        Put("\r");
    }
    Number("  this program's first turn at", loop); Put("\r");
    Number("  disk read at", readAt); Number(" took", read); Number(" error", (UInt32)-(long)err); Put("\r");
    Number("  disk read later took", later); Number(" error", (UInt32)-(long)err2); Put("\r");
    for (i = 0; i < gaps; i++) { Number("  no turn at", gap[i].at); Number(" for", gap[i].length); Put("\r"); }
}

static Boolean Run(void)
{
    UInt32 sleeps, still;
    int i, moved = 0;
    if (!Look()) { Put("not the right driver\r"); return Save(); }
    Put("\rbefore\r");
    Sample();
    Records();
    (void)Stop(60);
    Sample();
    Records();
    (void)Save();
    sleeps = gReport.leaves;
    {
        OSErr err;
        UInt32 t = DiskRead(&err);
        Number("disk read awake took", t); Number(" error", (UInt32)-(long)err); Put("\r");
    }
    StartCamera();
    TimeThem();
    Say("\pReady. Leave this open and choose Special > Sleep.", "\pA key ends it.");
    while (!gWoke)
        if (Stop(1)) { StopCamera(); LeaveThem(); Put("\rended by a key\r"); return Save(); }
    StopCamera();
    Comeback();
    LeaveThem();
    SavePhotos();
    Folder(kExtensionFolderType, "Extensions");
    Folder(kControlPanelFolderType, "Control Panels");
    Folder(kStartupFolderType, "Startup Items");
    (void)Call(false, kSleepReportCode, &gReport);
    if (gReport.leaves == sleeps) Put("the driver did not see a sleep\r");
    Say("\pAwake. Keep moving the cursor for 12 seconds.", "\pTwo beeps when it is over.");
    Put("\rafter\r");
    for (i = 0; i < 12; i++) {
        still = Low4(0x828);
        Sample();
        if (i == 0 || i == 3) Records();
        if (i == 0 || i == 3) (void)Save();             /* a freeze must not take it away */
        (void)Stop(60);
        if (Low4(0x828) != still) moved++;              /* the finger alone did it */
    }
    Item("seconds in which the finger moved the cursor", (UInt32)moved);
    Records();
    (void)Look();
    if (gDiskFile) (void)FSClose(gDiskFile);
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
