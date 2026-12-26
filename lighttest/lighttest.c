/* LightTest: does the Radeon control the panel's light on the 12" iBook G4 (PowerBook6,7)?
 * Half light for 3 s, light off for 4 s, then the register exactly as it was. Only the light's own bits of
 * LVDS_GEN_CNTL change; the panel keeps its power and picture. Nothing sleeps. A restart undoes it all.
 * Log: "Light Test" on the desktop. Written with the help of Claude (Anthropic). */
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
#include <Gestalt.h>
#include <NameRegistry.h>

#define LVDS_GEN_CNTL   0x02D0
#define kLevelMask      0x0000FF00UL        /* light level, 0 to 255 */
#define kLevelShift     8
#define kModulation     0x00010000UL        /* LVDS_BL_MOD_EN */
#define kLightOn        0x00080000UL        /* LVDS_BLON */

static volatile UInt8 *gRegs;
static short gFile = 0;

static UInt32 Reg(UInt32 at)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1" : "=r"(v) : "r"(gRegs + at));
    __asm__ volatile("eieio");
    return v;
}
static void SetReg(UInt32 at, UInt32 v)
{
    __asm__ volatile("stwbrx %0,0,%1" : : "r"(v), "r"(gRegs + at) : "memory");
    __asm__ volatile("eieio");
}

static void Log(const char *what, UInt32 v)
{
    static const char h[] = "0123456789ABCDEF";
    char line[80];
    long n = 0;
    int i;
    while (*what && n < 60) line[n++] = *what++;
    line[n++] = ' ';
    for (i = 28; i >= 0; i -= 4) line[n++] = h[(v >> i) & 15];
    line[n++] = '\r';
    (void)FSWrite(gFile, &n, line);
}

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

static void Run(void)
{
    UInt32 was, half;
    unsigned long t;
    long v;

    if (Gestalt('cput', &v) == noErr) Log("cput", (UInt32)v);
    if (Gestalt('powr', &v) == noErr) Log("powr", (UInt32)v);
    if (FindCard() != noErr) { Log("card not found", 0); return; }
    was = Reg(LVDS_GEN_CNTL);
    Log("before", was);
    if (!(was & kLightOn)) { Log("light not under this register: nothing was changed", was); return; }

    half = (was & ~kLevelMask) | (((was & kLevelMask) >> (kLevelShift + 1)) << kLevelShift);
    SetReg(LVDS_GEN_CNTL, half);
    Log("half", Reg(LVDS_GEN_CNTL));
    Delay(3 * 60, &t);
    SetReg(LVDS_GEN_CNTL, was & ~(kLevelMask | kModulation | kLightOn));
    Log("off", Reg(LVDS_GEN_CNTL));
    Delay(4 * 60, &t);
    SetReg(LVDS_GEN_CNTL, was);
    Log("after", Reg(LVDS_GEN_CNTL));
}

int main(void)
{
    long dir;
    short vol;
    FSSpec spec;
    Rect r;
    WindowPtr w;
    EventRecord e;
    int saved = 0;

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();

    if (FindFolder(kOnSystemDisk, kDesktopFolderType, kDontCreateFolder, &vol, &dir) == noErr) {
        (void)FSMakeFSSpec(vol, dir, "\pLight Test", &spec);
        (void)FSpDelete(&spec);
        if (FSpCreate(&spec, 'ttxt', 'TEXT', smSystemScript) == noErr && FSpOpenDF(&spec, fsWrPerm, &gFile) == noErr) {
            Run();
            (void)FSClose(gFile);
            saved = 1;
        }
    }

    SetRect(&r, 60, 80, 460, 160);
    w = NewWindow(NULL, &r, "\pLight Test", true, noGrowDocProc, (WindowPtr)-1L, false, 0);
    SetPort(w);
    TextSize(12);
    MoveTo(16, 30);
    DrawString(saved ? "\pSaved: Light Test, on the desktop." : "\pThe file could not be written.");
    MoveTo(16, 52);
    DrawString("\pClick or press a key to quit.");
    FlushEvents(everyEvent, 0);
    while (!(WaitNextEvent(everyEvent, &e, 30, NULL) && (e.what == mouseDown || e.what == keyDown))) {}
    return 0;
}
