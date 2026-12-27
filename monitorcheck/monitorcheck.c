/* MonitorCheck: what the Mac knows about its screens. It only reads: what Monitor Support did, every display node with its
 * properties, the drivers, and the graphics chip's registers for the second output. Run once with nothing on the second output and
 * once started with a monitor there; the difference tells how to know that a monitor is there. Log: "Monitor Log" on the desktop.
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
#include "../monitorsupport/monitorsupport.h"

static char gText[60000];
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
/* ---- Monitor Support ---- */
static void Mode(const char *what, const ScreenMode *m)
{
    Put(what); Put("\r");
    Item("  error", (UInt32)m->error);
    Item("  depth mode", m->mode);
    Item("  resolution", m->id);
    Item("  picture at", m->base);
}
static void Extension(void)
{
    long value;
    const MonitorStatus *s;
    if (Gestalt(kMonitorSelector, &value) != noErr) { Put("Monitor Support is not there\r"); return; }
    s = (const MonitorStatus *)value;
    if (s->magic != kMonitorMagic) { Put("Monitor Support: another version\r"); return; }
    Item("Monitor Support: state (64 is ready)", (UInt32)s->state);
    Item("  error", (UInt32)s->error);
    Item("  driver", (UInt32)s->ref);
    Item("  generic drivers", (UInt32)s->generic);
    Item("  screen at", s->gdBase);
    Item("  row bytes", s->gdRow);
    Item("  depth", s->gdDepth);
    Item("  mode", s->gdMode);
    Mode("  before", &s->before);
    Mode("  after", &s->after);
    Item("  picture moved", (UInt32)s->moved);
    Item("  gamma handed over", (UInt32)s->gamma);
    Item("  hold before", s->holdBefore);
    Item("  hold replaced", s->holdReplaced);
    Item("  hold after", s->holdAfter);
    Item("  light driver", (UInt32)s->light);
    Item("  second output (1 a monitor, 2 none)", (UInt32)s->second);
    Item("    its driver", (UInt32)s->secondRef);
    Item("    error", (UInt32)s->removeError);
    Item("    error, second try", (UInt32)s->disableError);
    Item("    screens before", (UInt32)s->screensBefore);
    Item("    screens after", (UInt32)s->screensAfter);
}
static void Screens(void)
{
    GDHandle d;
    for (d = GetDeviceList(); d; d = GetNextDevice(d)) {
        PixMapPtr m = *(**d).gdPMap;
        Item("screen with driver", (UInt32)(long)(**d).gdRefNum);
        if (d == GetMainDevice()) Put("  main\r");
        Item("  flags", (UInt32)(unsigned short)(**d).gdFlags);
        Item("  mode", (UInt32)(**d).gdMode);
        Item("  left, top", (UInt32)(unsigned short)(**d).gdRect.left << 16 | (unsigned short)(**d).gdRect.top);
        Item("  right, bottom", (UInt32)(unsigned short)(**d).gdRect.right << 16 | (unsigned short)(**d).gdRect.bottom);
        Item("  picture at", (UInt32)m->baseAddr);
        Item("  row bytes", (UInt32)(m->rowBytes & 0x3FFF));
        Item("  depth", (UInt32)m->pixelSize);
    }
}

/* ---- native drivers ---- */
static void NodeName(const RegEntryID *node)
{
    char name[64];
    RegPropertyValueSize size = sizeof(name);
    if (RegistryPropertyGet(node, "name", name, &size) == noErr && size > 0) Bytes(name, (long)size - 1);
    else Put("?");
}

typedef OSErr (*InfoProc)(short ref, UInt16 *unit, UInt32 *flags, UInt32 *opens, StringPtr name, RegEntryID *device,
                          void *where, CFragConnectionID *id, void *entry, void *description);
static void Drivers(void)
{
    CFragConnectionID id;
    Ptr start;
    Str255 message;
    CFragSymbolClass kind;
    InfoProc info;
    short unit, count = *(volatile short *)0x1D2;
    OSErr err = GetSharedLibrary("\pDriverLoaderLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, message);
    if (err == noErr) err = FindSymbol(id, "\pGetDriverInformation", (Ptr *)&info, &kind);
    Item("GetDriverInformation: error", (UInt32)(long)err);
    Item("units", (UInt32)count);
    if (err != noErr) return;
    for (unit = 0; unit < count; unit++) {
        static UInt32 where[256], entry[16], description[512];      /* larger than what is written */
        UInt32 flags[4], opens[4];
        UInt16 number[4];
        CFragConnectionID from[4];
        RegEntryID device[2];
        Str255 name;
        name[0] = 0;
        flags[0] = opens[0] = 0;
        (void)RegistryEntryIDInit(&device[0]);
        if ((*info)((short)~unit, number, flags, opens, name, &device[0], where, from, entry, description) != noErr) continue;
        Bytes(name + 1, name[0]);
        Put(" on "); NodeName(&device[0]);
        Item("  ref", (UInt32)(long)(short)~unit);
        Item("    flags", flags[0]);
        Item("    opens", opens[0]);
    }
}

/* ---- display nodes ---- */
static void Hex(const UInt8 *p, long n)
{
    char s[4];
    long i;
    s[2] = ' '; s[3] = 0;
    for (i = 0; i < n; i++) {
        s[0] = "0123456789ABCDEF"[p[i] >> 4];
        s[1] = "0123456789ABCDEF"[p[i] & 15];
        Put(s);
    }
}
static void Properties(const RegEntryID *node)
{
    static UInt8 value[256];
    RegPropertyIter cookie;
    RegPropertyNameBuf name;
    Boolean done = false;
    int n = 0;
    if (RegistryPropertyIterateCreate(node, &cookie) != noErr) return;
    while (n++ < 100 && RegistryPropertyIterate(&cookie, name, &done) == noErr && !done) {
        RegPropertyValueSize size = 0;
        Put("  "); Put(name);
        if (RegistryPropertyGetSize(node, name, &size) != noErr) { Put(" ?\r"); continue; }
        Item(": bytes", (UInt32)size);
        if (size == 0 || size > sizeof(value) || RegistryPropertyGet(node, name, value, &size) != noErr) continue;
        Put("    "); Hex(value, (long)size); Put("\r    "); Bytes(value, (long)size); Put("\r");
    }
    (void)RegistryPropertyIterateDispose(&cookie);
}
static void Displays(void)
{
    RegEntryIter cookie;
    RegEntryID node;
    Boolean done = false;
    RegEntryIterationOp op = kRegIterSubTrees;
    int found = 0;
    if (RegistryEntryIterateCreate(&cookie) != noErr) return;
    while (found < 8) {
        (void)RegistryEntryIDInit(&node);
        if (RegistryEntrySearch(&cookie, op, &node, &done, "device_type", "display", 8) != noErr || done) break;
        op = kRegIterContinue;
        found++;
        Put("display node "); NodeName(&node); Put("\r");
        Properties(&node);
        (void)RegistryEntryIDDispose(&node);
    }
    (void)RegistryEntryIterateDispose(&cookie);
}

/* ---- the graphics chip ---- */
static void Chip(void)
{
    static const struct { const char *name; UInt32 at; } want[] = {
        { "CRTC_GEN_CNTL", 0x50 }, { "CRTC_EXT_CNTL", 0x54 }, { "DAC_CNTL", 0x58 }, { "GPIO_VGA_DDC", 0x60 }, { "GPIO_DVI_DDC", 0x64 },
        { "GPIO_MONID", 0x68 }, { "GPIO_CRT2_DDC", 0x6C }, { "DAC_CNTL2", 0x7C }, { "FP_GEN_CNTL", 0x284 }, { "FP2_GEN_CNTL", 0x288 },
        { "LVDS_GEN_CNTL", 0x2D0 }, { "CRTC2_H_TOTAL_DISP", 0x300 }, { "CRTC2_V_TOTAL_DISP", 0x308 }, { "CRTC2_OFFSET", 0x324 },
        { "CRTC2_PITCH", 0x32C }, { "CRTC2_GEN_CNTL", 0x3F8 }, { "TV_DAC_CNTL", 0x88C }, { "DISP_OUTPUT_CNTL", 0xD64 } };
    RegEntryIter cookie;
    RegEntryID entry;
    Boolean done = false;
    UInt32 assigned[40], mapped[8], regs = 0;
    RegPropertyValueSize size = sizeof(assigned), mappedSize = sizeof(mapped);
    long i;
    (void)RegistryEntryIDInit(&entry);
    if (RegistryEntryIterateCreate(&cookie) != noErr) return;
    if (RegistryEntrySearch(&cookie, kRegIterSubTrees, &entry, &done, "name", "ATY,SnowyParent", 16) == noErr && !done &&
        RegistryPropertyGet(&entry, "assigned-addresses", assigned, &size) == noErr &&
        RegistryPropertyGet(&entry, "AAPL,address", mapped, &mappedSize) == noErr)
        for (i = 0; i * 5 + 4 < (long)size / 4 && i < (long)mappedSize / 4; i++)
            if ((assigned[i * 5] & 0xFF) == 0x18 && assigned[i * 5 + 4] >= 0x1000) regs = mapped[i];
    (void)RegistryEntryIterateDispose(&cookie);
    Item("chip's registers", regs);
    if (!regs) return;
    for (i = 0; i < (long)(sizeof(want) / sizeof(want[0])); i++) {
        UInt32 v;
        __asm__ volatile("lwbrx %0,0,%1\n\teieio" : "=r"(v) : "r"(regs + want[i].at));
        Put("  "); Item(want[i].name, v);
    }
}

static void Run(void)
{
    UInt32 globals = *(volatile UInt32 *)0xD18;
    Extension();
    if (globals >= 0x1000 && !(globals & 3) && globals < *(volatile UInt32 *)0x108)
        Item("hold now", *(volatile UInt32 *)(globals + 0x538));
    Put("\r"); Screens();
    Put("\r"); Displays();
    Put("\r"); Chip();
    Put("\r"); Drivers();
}

static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pMonitor Log", &spec);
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

    Run();
    saved = Save();
    SetRect(&r, 60, 80, 500, 160);
    w = NewWindow(NULL, &r, "\pMonitor Log", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Monitor Log, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
