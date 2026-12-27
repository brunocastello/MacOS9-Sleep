/* HoldOwner: which drivers keep the Power Manager from sleeping? It only reads: every native driver with its device,
 * every display node, and the hold's count. Expected: ".Display_Video_Apple_COFB", the ROM's generic screen driver, on
 * the second output ATY,Snowy_B (docs/FINDINGS.md). Log: "Hold Owner" on the desktop.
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
/* ---- registered? ---- */
static void Registered(void)
{
    CFragConnectionID id;
    Ptr start;
    Str255 message;
    CFragSymbolClass kind;
    UInt32 globals = *(volatile UInt32 *)0xD18;
    OSErr err = GetSharedLibrary("\pMPLibrary", kPowerPCCFragArch, kReferenceCFrag, &id, &start, message);
    Item("MPLibrary: error", (UInt32)(long)err);
    if (err == noErr) {
        long (*ready)(void);
        long (*plugin)(long, long, long, long, long);
        if (FindSymbol(id, "\p_MPIsFullyInitialized", (Ptr *)&ready, &kind) == noErr) Item("MP ready", (UInt32)(*ready)());
        else Put("no _MPIsFullyInitialized\r");
        if (FindSymbol(id, "\pMPCpuPlugin", (Ptr *)&plugin, &kind) == noErr)
            Item("plugin's count of processors (FFFF8D9A: none registered)", (UInt32)(*plugin)(0, 0, 0, 0, 0));
        else Put("no MPCpuPlugin\r");
    }
    if (globals >= 0x1000 && !(globals & 3) && globals < *(volatile UInt32 *)0x108)
        Item("Power Manager holds sleep back", *(volatile UInt32 *)(globals + 0x538));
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

static void Displays(void)
{
    static const char *const want[] = { "driver-ref", "driver-ist", "AAPL,address", "address", "width", "display-type" };
    RegEntryIter cookie;
    RegEntryID node;
    Boolean done = false;
    RegEntryIterationOp op = kRegIterSubTrees;
    int i, found = 0;
    if (RegistryEntryIterateCreate(&cookie) != noErr) return;
    while (found < 8) {
        (void)RegistryEntryIDInit(&node);
        if (RegistryEntrySearch(&cookie, op, &node, &done, "device_type", "display", 8) != noErr || done) break;
        op = kRegIterContinue;
        found++;
        Put("display node "); NodeName(&node); Put("\r");
        for (i = 0; i < 6; i++) {
            RegPropertyValueSize size = 0;
            if (RegistryPropertyGetSize(&node, want[i], &size) == noErr) { Put("  "); Item(want[i], (UInt32)size); }
        }
        (void)RegistryEntryIDDispose(&node);
    }
    (void)RegistryEntryIterateDispose(&cookie);
    Item("display nodes", (UInt32)found);
}

static void Run(void)
{
    Registered();
    Put("\r");
    Displays();
    Put("\r");
    Drivers();
}

static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pHold Owner", &spec);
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
    w = NewWindow(NULL, &r, "\pHold Owner", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Hold Owner, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
