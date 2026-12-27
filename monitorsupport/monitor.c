/* Monitor Support: gives the iBook's built-in panel our own screen driver (video/snowy.c), without a change to the Mac OS ROM file.
 *
 * The Mac starts with the ROM's generic screen driver. While extensions load, this one replaces it by ours, from its
 * resource 'ndrv' 128, and helps the ROM's light driver find the screen. The screen of the second output goes away if no
 * monitor was there when the Mac was switched on: Open Firmware notes that in the output's "display-type". Only on a Mac in the table below, and only if the
 * panel is run by the generic driver; otherwise it changes nothing. It must load before Sleep Support, as the alphabet has it.
 * If a monitor was there, its output gets our driver too (the same source, built for the second output; resource 'ndrv' 129).
 * With Shift held at startup it does not load, and the generic driver goes on.
 * Written with the help of Claude (Anthropic). */
#include <CodeFragments.h>
#include <Devices.h>
#include <Displays.h>
#include <Gestalt.h>
#include <MixedMode.h>
#include <NameRegistry.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Video.h>
#include "monitorsupport.h"

static const struct { const char *mac, *panel, *second; } kMacs[] = {
    { "PowerBook6,7", "ATY,Snowy_A", "ATY,Snowy_B" },      /* iBook G4, mid 2005 */
#ifdef MONITOR_SUPPORT_EMULATOR
    { "PowerMac3,1", "QEMU,VGA", "QEMU,VGA" },          /* QEMU's mac99, with QEMU's own driver in the resource */
#endif
};

#define L(a) (*(volatile UInt32 *)(a))
#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
static MonitorStatus gStatus;

typedef OSErr (*InformationProc)(DriverRefNum, UnitNumber *, DriverFlags *, DriverOpenCount *, StringPtr, RegEntryID *,
                                 CFragSystem7Locator *, CFragConnectionID *, DriverEntryPointPtr *, DriverDescription *);
typedef OSErr (*ReplaceProc)(DriverRefNum, CFragConnectionID);
typedef void (*AcknowledgeProc)(Boolean hold);
static InformationProc gInformation;
static ReplaceProc gReplace;
static AcknowledgeProc gAcknowledge;

static Boolean InRAM(UInt32 a) { return a >= 0x3000 && a < L(0x108) - 4 && !(a & 3); }
static Boolean Same(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static Boolean IsNamed(ConstStr255Param a, ConstStr255Param b)
{
    int i;
    for (i = 0; i <= b[0]; i++) if (a[i] != b[i]) return false;
    return true;
}
/* The node's property is this text (the first of a list, for "compatible"). */
static Boolean Says(const RegEntryID *node, const char *property, const char *text)
{
    static char value[256];
    RegPropertyValueSize size = sizeof(value) - 1;
    if (RegistryPropertyGet(node, property, value, &size) != noErr) return false;
    value[size] = 0;
    return Same(value, text);
}

static const char *gSecondName;
static const char *Panel(void)
{
    RegEntryID root;
    const char *panel = 0;
    int i;
    (void)RegistryEntryIDInit(&root);
    if (RegistryCStrEntryLookup(NULL, "Devices:device-tree", &root) != noErr) return 0;
    for (i = 0; i < COUNT(kMacs); i++) if (Says(&root, "compatible", kMacs[i].mac)) { panel = kMacs[i].panel; gSecondName = kMacs[i].second; }
    (void)RegistryEntryIDDispose(&root);
    return panel;
}

static Boolean FindLibraries(void)
{
    CFragConnectionID id;
    CFragSymbolClass kind;
    Ptr start = 0;
    Str255 text;
    if (GetSharedLibrary("\pDriverLoaderLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, text) != noErr) return false;
    if (FindSymbol(id, "\pGetDriverInformation", (Ptr *)&gInformation, &kind) != noErr) return false;
    if (FindSymbol(id, "\pReplaceDriverWithFragment", (Ptr *)&gReplace, &kind) != noErr) return false;
    if (GetSharedLibrary("\pNativePowerMgrLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, text) != noErr) return false;
    return FindSymbol(id, "\pPMBridgeAcknowledge", (Ptr *)&gAcknowledge, &kind) == noErr;
}
static UInt32 Hold(void) { UInt32 globals = L(0xD18); return InRAM(globals) && InRAM(globals + 0x538) ? L(globals + 0x538) : 0; }

/* ---- the light ---- */
/* The iBook's backlight node makes the ROM's light driver (backlight 2.1.1) look for a display whose name begins with "NVDA". It
 * looks again at every request until it has found one, so the name it wants is all there is to change. */
static long HelpLight(UInt32 entry)
{
    UInt32 data;
    char *want;
    if (!InRAM(entry)) return -1;
    data = L(entry + 4) - 0x14C;            /* from DoDriverIO's r2 to the start of its data */
    if (!InRAM(data) || L(data + 0x160) != 'mtej' || !Same((const char *)(data + 0x169), "backlight")) return -1;
    want = (char *)(data + 0xEBA);
    if (Same(want, "ATY,")) return 2;
    if (!Same(want, "NVDA")) return -1;
    want[0] = 'A'; want[1] = 'T'; want[2] = 'Y'; want[3] = ',';
    return 1;
}

/* ---- the drivers ---- */
static UInt32 gLightEntry;
static Boolean gSecondGeneric;              /* it is run by the generic driver */
static Boolean gEmpty;                      /* the second output: no monitor was there at startup */
static Boolean gOurs, gOther;               /* the panel is run by our driver; by neither ours nor the generic one */
static void LookAtDrivers(const char *panel)
{
    short units = *(volatile short *)0x1D2, i;
    for (i = 0; i < units; i++) {
        UnitNumber unit;
        DriverFlags flags;
        DriverOpenCount opened = 0;
        RegEntryID device;
        CFragSystem7Locator place;
        CFragConnectionID fragment;
        DriverEntryPointPtr entry = 0;
        static DriverDescription description;
        Str255 name;
        Boolean generic, on;
        name[0] = 0;
        (void)RegistryEntryIDInit(&device);
        if (gInformation((DriverRefNum)~i, &unit, &flags, &opened, name, &device, &place, &fragment, &entry, &description) != noErr) continue;
        if (IsNamed(name, "\p.Backlight")) gLightEntry = (UInt32)entry;
        generic = IsNamed(name, "\p.Display_Video_Apple_COFB");
        if (generic) gStatus.generic++;
        if (name[0] < 9 || name[1] != '.' || name[2] != 'D' || name[3] != 'i' || name[4] != 's' || name[5] != 'p') continue;
        on = Says(&device, "name", panel);
#ifdef MONITOR_SUPPORT_EMULATOR             /* its two screens have the same name */
        on = on && (**GetMainDevice()).gdRefNum == (short)~i;
        if (!on && generic) { gStatus.secondRef = (short)~i; gEmpty = true; }
#else
        if (Says(&device, "name", gSecondName)) { gStatus.secondRef = (short)~i; gSecondGeneric = generic && opened; gEmpty = Says(&device, "display-type", "NONE"); }
#endif
        if (!on) continue;
        if (IsNamed(name, "\p.Display_Snowy")) gOurs = true;
        else if (generic && opened) gStatus.ref = (short)~i;
        else gOther = true;
    }
}

static OSErr Ask(long ref, short code, void *record, Boolean control)
{
    CntrlParam pb;
    int i;
    for (i = 0; i < (int)sizeof(pb); i++) ((char *)&pb)[i] = 0;
    pb.ioCRefNum = (short)ref;
    pb.csCode = code;
    *(void **)pb.csParam = record;
    return control ? PBControlSync((ParmBlkPtr)&pb) : PBStatusSync((ParmBlkPtr)&pb);
}
static void See(long ref, ScreenMode *to)
{
    VDSwitchInfoRec mode;
    mode.csMode = 0; mode.csData = 0; mode.csPage = 0; mode.csBaseAddr = 0; mode.csReserved = 0;
    to->error = Ask(ref, cscGetCurMode, &mode, false);
    to->mode = mode.csMode;
    to->id = mode.csData;
    to->base = (UInt32)mode.csBaseAddr;
    to->page = mode.csPage;
}
/* Mac OS 9 expects a screen with gamma 1.8. The iBook's panel says 2.2 in its EDID (byte 23: 0x78), and so do nearly all
 * external monitors. This table makes 1.8 of it: 255 * (i / 255) ^ (1.8 / 2.2). The generic driver's "Mac Standard Gamma",
 * exponent 0.70, is for picture tubes of about 2.6 and gives 1.54 here: too light. Without a table it is 2.2: too dark. */
static const struct { short version, type, formula, channels, count, width; UInt8 data[256]; } gGamma =
    { 0, 0, 0, 1, 256, 8, {
      0, 3, 5, 7, 9, 10, 12, 13, 15, 17, 18, 19, 21, 22, 24, 25,
      26, 28, 29, 30, 32, 33, 34, 36, 37, 38, 39, 41, 42, 43, 44, 45,
      47, 48, 49, 50, 51, 53, 54, 55, 56, 57, 58, 59, 61, 62, 63, 64,
      65, 66, 67, 68, 69, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81,
      82, 83, 84, 85, 86, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98,
      99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
      115, 116, 117, 118, 119, 120, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129,
      130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 140, 141, 142, 143, 144,
      145, 146, 147, 148, 149, 150, 151, 152, 152, 153, 154, 155, 156, 157, 158, 159,
      160, 161, 162, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 171, 172, 173,
      174, 175, 176, 177, 178, 179, 179, 180, 181, 182, 183, 184, 185, 186, 187, 187,
      188, 189, 190, 191, 192, 193, 194, 194, 195, 196, 197, 198, 199, 200, 200, 201,
      202, 203, 204, 205, 206, 206, 207, 208, 209, 210, 211, 212, 212, 213, 214, 215,
      216, 217, 218, 218, 219, 220, 221, 222, 223, 223, 224, 225, 226, 227, 228, 229,
      229, 230, 231, 232, 233, 234, 234, 235, 236, 237, 238, 239, 239, 240, 241, 242,
      243, 243, 244, 245, 246, 247, 248, 248, 249, 250, 251, 252, 253, 253, 254, 255 } };

/* QuickDraw's record of the screen that this driver runs */
static GDHandle Screen(long ref)
{
    GDHandle d;
    for (d = GetDeviceList(); d; d = GetNextDevice(d)) if ((**d).gdRefNum == ref) return d;
    return 0;
}

/* ---- our driver in the place of the generic one ---- */
/* 0: nothing was changed, 1: the driver was taken out, but ours did not start, 2: done */
static int Replace(long ref, GDHandle screen, short resource, ScreenMode *before, ScreenMode *after, long *error)
{
    CFragConnectionID driver;
    VDGammaRecord gamma;
    PixMapPtr map;
    THz zone;
    UInt32 hold;
    Handle h = Get1Resource('ndrv', resource);
    Ptr room, at, start = 0;
    Str255 text;
    long size;
    if (!h) { *error = resNotFound; return 0; }
    size = GetHandleSize(h);
    room = NewPtrSys(size + 16);
    if (!room) { *error = memFullErr; return 0; }
    at = (Ptr)(((UInt32)room + 15) & ~15UL);
    BlockMoveData(*h, at, size);
    ReleaseResource(h);
    zone = GetZone();
    SetZone(SystemZone());
    *error = GetMemFragment(at, size, "\pOur Screen Driver", kPrivateCFragCopy, &driver, &start, text);
    if (*error != noErr) { SetZone(zone); DisposePtr(room); return 0; }
    See(ref, before);
    hold = Hold();
    HideCursor();
    *error = gReplace((DriverRefNum)ref, driver);
    SetZone(zone);
    if (*error != noErr) { ShowCursor(); return 1; }
    /* The generic driver took a hold on sleep when it was opened. It lets go when it is replaced; if not, do it here. */
    if (hold && Hold() == hold) gAcknowledge(false);
    See(ref, after);
    if (after->error == noErr) {
        (**screen).gdMode = (long)after->mode;              /* our numbers for the depths are not the generic driver's */
        map = *(**screen).gdPMap;
        if (after->base && after->base != (UInt32)map->baseAddr) {
            if (L(0x824) == (UInt32)map->baseAddr) L(0x824) = after->base;      /* ScrnBase */
            map->baseAddr = (Ptr)after->base;
            gStatus.moved++;
        }
    }
    gamma.csGTable = (Ptr)&gGamma;
    if (Ask(ref, cscSetGamma, &gamma, true) == noErr) gStatus.gamma++;
    ShowCursor();
    return 2;
}

/* ---- the second output ---- */
static long Screens(void)
{
    GDHandle d;
    long n = 0;
    for (d = GetDeviceList(); d; d = GetNextDevice(d)) n++;
    return n;
}
static long LookAtSecond(void)
{
    GDHandle screen = gStatus.secondRef ? Screen(gStatus.secondRef) : 0;
    Handle state = 0;
    long result = 2;
    int done;
    gStatus.screensBefore = gStatus.screensAfter = Screens();
    if (!screen) return 0;
    if (!gEmpty) {
        if (gStatus.state != kMonitorReady || !gSecondGeneric) return 1;
        done = Replace(gStatus.secondRef, screen, 129, &gStatus.secondBefore, &gStatus.secondAfter, &gStatus.secondError);
        return done == 2 ? 3 : -2;
    }
    if (screen == GetMainDevice()) return -1;
    gStatus.removeError = DMBeginConfigureDisplays(&state);
    if (gStatus.removeError != noErr) return -1;
    gStatus.removeError = DMRemoveDisplay(screen, state);
    if (gStatus.removeError != noErr) {
        gStatus.disableError = DMDisableDisplay(screen, state);
        if (gStatus.disableError != noErr) result = -1;
    }
    (void)DMEndConfigureDisplays(state);
    gStatus.screensAfter = Screens();
    return result;
}

static long Start(void)
{
    const char *panel = Panel();
    GDHandle screen;
    PixMapPtr map;
    int done;
    if (!panel) return kMonitorUnknownMac;
    if (!FindLibraries()) return kMonitorNoLibrary;
    LookAtDrivers(panel);
    if (gOurs) return kMonitorDoneByROM;
    if (gOther) return kMonitorOtherDriver;
    if (!gStatus.ref) return kMonitorNoPanel;
    screen = Screen(gStatus.ref);
    if (!screen) return kMonitorNoScreen;
    map = *(**screen).gdPMap;
    gStatus.gdBase = (UInt32)map->baseAddr;
    gStatus.gdRow = (UInt32)(map->rowBytes & 0x3FFF);
    gStatus.gdDepth = (UInt32)map->pixelSize;
    gStatus.gdMode = (UInt32)(**screen).gdMode;
    gStatus.holdBefore = Hold();
    done = Replace(gStatus.ref, screen, 128, &gStatus.before, &gStatus.after, &gStatus.error);
    gStatus.holdAfter = Hold();
    return done == 0 ? kMonitorBadFragment : done == 1 ? kMonitorReplaceFailed : kMonitorReady;
}

static pascal void Entry(void)
{
    gStatus.magic = kMonitorMagic;
    (void)NewGestaltValue(kMonitorSelector, (long)&gStatus);
    gStatus.state = Start();
    if (gStatus.state == kMonitorReady && gLightEntry) gStatus.light = HelpLight(gLightEntry);
    if (gStatus.state == kMonitorReady || gStatus.state == kMonitorDoneByROM) gStatus.second = LookAtSecond();
}
/* sleepsupport/loader.c, 68K code, calls this */
RoutineDescriptor MonitorSupportEntry = BUILD_ROUTINE_DESCRIPTOR(kPascalStackBased, Entry);
