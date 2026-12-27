/* Monitor Probe: replaces the running driver of the main display with the one in its own resource 'ndrv' 128, while the
 * extensions load, and notes what happened. A question for the emulator, not a product. Gestalt 'MonP' gives the notes.
 * Written with the help of Claude (Anthropic). */
#include <CodeFragments.h>
#include <Devices.h>
#include <Gestalt.h>
#include <MixedMode.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Video.h>

typedef struct { long err; UInt32 entry, version; long opened; char name[32]; long modeErr; UInt32 mode, base, id; } Look;
static struct {
    UInt32 magic;
    long step, ref, error;                  /* step: how far it came */
    UInt32 gdBase; long gdRow, gdDepth;
    Look before, after;
} gNotes;

typedef OSErr (*InformationProc)(DriverRefNum, UnitNumber *, DriverFlags *, DriverOpenCount *, StringPtr, RegEntryID *,
                                 CFragSystem7Locator *, CFragConnectionID *, DriverEntryPointPtr *, DriverDescription *);
typedef OSErr (*ReplaceProc)(DriverRefNum, CFragConnectionID);
static InformationProc gInformation;
static ReplaceProc gReplace;

static void See(Look *to, short ref)
{
    UnitNumber unit;
    DriverFlags flags;
    DriverOpenCount opened = 0;
    RegEntryID device;
    CFragSystem7Locator place;
    CFragConnectionID fragment;
    DriverEntryPointPtr entry = 0;
    static DriverDescription description;
    static VDSwitchInfoRec mode;
    VDSwitchInfoRec *p = &mode;
    Str255 name;
    CntrlParam pb;
    int i;
    to->err = gInformation(ref, &unit, &flags, &opened, name, &device, &place, &fragment, &entry, &description);
    to->entry = (UInt32)entry;
    to->version = *(UInt32 *)&description.driverType.version;
    to->opened = opened;
    for (i = 0; i < 31 && i < name[0]; i++) to->name[i] = name[i + 1];
    for (i = 0; i < (int)sizeof(pb); i++) ((char *)&pb)[i] = 0;
    pb.ioCRefNum = ref;
    pb.csCode = cscGetCurMode;
    *(VDSwitchInfoRec **)pb.csParam = p;
    to->modeErr = PBStatusSync((ParmBlkPtr)&pb);
    to->mode = mode.csMode;
    to->id = mode.csData;
    to->base = (UInt32)mode.csBaseAddr;
}

static pascal void Entry(void)
{
    CFragConnectionID id, driver;
    CFragSymbolClass kind;
    Ptr start = 0, at;
    Str255 text;
    Handle h;
    GDHandle screen;
    gNotes.magic = 'MonQ';
    (void)NewGestaltValue('MonP', (long)&gNotes);
    if (GetSharedLibrary("\pDriverLoaderLib", kPowerPCCFragArch, kReferenceCFrag, &id, &start, text) != noErr) return;
    gNotes.step = 1;
    if (FindSymbol(id, "\pGetDriverInformation", (Ptr *)&gInformation, &kind) != noErr) return;
    if (FindSymbol(id, "\pReplaceDriverWithFragment", (Ptr *)&gReplace, &kind) != noErr) return;
    gNotes.step = 2;
    screen = GetMainDevice();
    if (!screen) return;
    gNotes.ref = (**screen).gdRefNum;
    gNotes.gdBase = (UInt32)(**(**screen).gdPMap).baseAddr;
    gNotes.gdRow = (**(**screen).gdPMap).rowBytes & 0x3FFF;
    gNotes.gdDepth = (**(**screen).gdPMap).pixelSize;
    See(&gNotes.before, (short)gNotes.ref);
    gNotes.step = 3;
    h = Get1Resource('ndrv', 128);
    if (!h) return;
    at = NewPtrSys(GetHandleSize(h) + 16);
    if (!at) return;
    at = (Ptr)(((UInt32)at + 15) & ~15UL);
    BlockMoveData(*h, at, GetHandleSize(h));
    gNotes.step = 4;
    gNotes.error = GetMemFragment(at, GetHandleSize(h), "\pNew Driver", kPrivateCFragCopy, &driver, &start, text);
    if (gNotes.error != noErr) return;
    gNotes.step = 5;
    gNotes.error = gReplace((short)gNotes.ref, driver);
    gNotes.step = 6;
    See(&gNotes.after, (short)gNotes.ref);
    gNotes.step = 7;
}
RoutineDescriptor MonitorProbeEntry = BUILD_ROUTINE_DESCRIPTOR(kPascalStackBased, Entry);
