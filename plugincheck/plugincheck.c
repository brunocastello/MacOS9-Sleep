/* PluginCheck: is Apple's CPU plugin (Extensions:Multiprocessing:Apple CPU Plugins) in use, and if not, why?
 * It only reads: the installed file, whether a plugin is registered, and each thing Core99Plugin 4.0.1 tests
 * before it registers (docs/FINDINGS.md). Log: "Plugin Check" on the desktop.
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
static void Ask(const char *what, OSType selector)
{
    long v = 0;
    OSErr err = Gestalt(selector, &v);
    Put("gestalt "); Item(what, err == noErr ? (UInt32)v : (UInt32)(long)err);
}

/* ---- the installed files ---- */
static void OnePlugin(short vol, long dir, ConstStr255Param name)
{
    static const UInt32 at[3] = { 0x700C, 0x7028, 0x6378 };     /* patched: 61030CFB 61051CFB 60000000 */
    short was = CurResFile(), file;
    int i;
    SetResLoad(false);
    file = HOpenResFile(vol, dir, name, fsRdPerm);
    SetResLoad(true);
    if (file == -1) { Item("  not opened:", (UInt32)(long)ResError()); return; }
    UseResFile(file);
    {
        Handle h = Get1Resource('cpup', 4);
        Item("  cpup resources", (UInt32)Count1Resources('cpup'));
        if (h) {
            const UInt8 *pef = (const UInt8 *)*h;
            UInt32 code = *(const UInt32 *)(pef + 60);
            Item("  cpup 4 size", (UInt32)GetHandleSize(h));
            for (i = 0; i < 3; i++) Item("  code word", *(const UInt32 *)(*h + code + at[i]));
            ReleaseResource(h);
        } else Item("  no cpup 4:", (UInt32)(long)ResError());
    }
    CloseResFile(file);
    UseResFile(was);
}

static void Folder(void)
{
    short vol;
    long dir;
    CInfoPBRec pb;
    Str255 name;
    short i;
    OSErr err = FindFolder(kOnSystemDisk, 'mpxf', kDontCreateFolder, &vol, &dir);
    Item("Multiprocessing folder: error", (UInt32)(long)err);
    if (err != noErr) return;
    for (i = 1; i < 50; i++) {
        pb.hFileInfo.ioCompletion = NULL;
        pb.hFileInfo.ioNamePtr = name;
        pb.hFileInfo.ioVRefNum = vol;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = i;
        if (PBGetCatInfoSync(&pb) != noErr) break;
        Put("in it: "); Bytes(name + 1, name[0]);
        if (pb.hFileInfo.ioFlAttrib & 0x10) { Put(" (folder)\r"); continue; }
        Put("  type "); Bytes(&pb.hFileInfo.ioFlFndrInfo.fdType, 4);
        Put(" creator "); Bytes(&pb.hFileInfo.ioFlFndrInfo.fdCreator, 4);
        Put("\r");
        if (pb.hFileInfo.ioFlFndrInfo.fdType == 'cpup') OnePlugin(vol, dir, name);
    }
    Item("things in it", (UInt32)(i - 1));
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

/* ---- what Core99Plugin looks for ---- */
static long Length(const char *s) { long n = 0; while (s[n]) n++; return n; }
static void Property(RegEntryID *node, const char *name, Boolean text)
{
    static UInt8 value[1024];
    RegPropertyValueSize size = 0;
    OSErr err = RegistryPropertyGetSize(node, name, &size);
    Put("  "); Put(name); Put(" ");
    if (err != noErr) { Item("error", (UInt32)(long)err); return; }
    Item("size", (UInt32)size);
    if (size == 0 || size > sizeof(value) || RegistryPropertyGet(node, name, value, &size) != noErr) return;
    if (text) { Put("    "); Bytes(value, size > 80 ? 80 : (long)size); Put("\r"); }
    else Item("   ", *(UInt32 *)value);
}
static void Node(const char *property, const char *value, const char *address)
{
    RegEntryIter cookie;
    RegEntryID node;
    Boolean done = false;
    OSErr err;
    Put("node "); Put(value);
    if (RegistryEntryIDInit(&node) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) { Put(" ?\r"); return; }
    err = RegistryEntrySearch(&cookie, kRegIterSubTrees, &node, &done, property, value, Length(value) + 1);
    Item(done ? " not found" : " error", (UInt32)(long)err);
    if (err == noErr && !done && address) {
        Property(&node, "compatible", true);
        Property(&node, address, false);
    }
    (void)RegistryEntryIDDispose(&node);
    (void)RegistryEntryIterateDispose(&cookie);
}

static void Run(void)
{
    Folder();
    Put("\r");
    Registered();
    Put("\r");
    Ask("nreg", 'nreg'); Ask("cfrg", 'cfrg'); Ask("cput", 'cput'); Ask("powr", 'powr'); Ask("mach", 'mach'); Ask("vm  ", 'vm  ');
    Item("kernel info version", *(volatile UInt16 *)0x68FFEFE4);
    Node("device_type", "pci", NULL);
    Node("name", "uni-n", "AAPL,address");
    Node("name", "uni-n", "reg");
    Node("name", "interrupt-controller", "AAPL,address");
    Node("name", "mac-io", "AAPL,address");
}

static Boolean Save(void)
{
    long dir, n = gUsed;
    short vol, file;
    FSSpec spec;
    Boolean ok;
    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) != noErr) return false;
    (void)FSMakeFSSpec(vol, dir, "\pPlugin Check", &spec);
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
    w = NewWindow(NULL, &r, "\pPlugin Check", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Plugin Check, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
