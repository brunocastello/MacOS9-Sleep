/* Video driver for the ATI Mobility Radeon 9550 (ATY,M12) of the 12" iBook G4 mid 2005, Mac OS 9.
 * The panel's own resolution and three smaller ones that the card's scaler stretches over it; each in 256,
 * thousands and millions. The panel's timings are never touched.
 * Sleep: radeonwake.c (GPL) and usbwake.c (ISC), both NOT TESTED in a real sleep yet.
 * Written with the help of Claude (Anthropic). */
#include <VideoServices.h>
#include <Video.h>
#include <Displays.h>
#include <DriverGestalt.h>
#include <DriverServices.h>
#include <NameRegistry.h>
#include <Devices.h>
#include <Errors.h>
#include <PCI.h>
#include <Power.h>
#include "diag.h"
#include "sleeptest.h"

#define CRTC_GEN_CNTL   0x0050
#define PALETTE_INDEX   0x00B0
#define PALETTE_DATA    0x00B4
#define H_TOTAL_DISP    0x0200
#define V_TOTAL_DISP    0x0208
#define CRTC_OFFSET     0x0224
#define CRTC_PITCH      0x022C
#define SURFACE_CNTL    0x0B00
#define kSwapFields     0x00F00000UL        /* SURFACE_CNTL: byte swapping of both memory windows */
#define kSwap16         0x00500000UL
#define kSwap32         0x00A00000UL
#define CRTC_OFFSET_CNTL 0x0228
#define kTiled          0x00008200UL        /* CRTC_OFFSET_CNTL: the screen is read in tiles */
#define SURFACE_LOWER(n) (0x0B04 + (n) * 0x10)
#define SURFACE_UPPER(n) (0x0B08 + (n) * 0x10)
#define SURFACE_INFO(n)  (0x0B0C + (n) * 0x10)
#define FP_HORZ_STRETCH 0x028C
#define FP_VERT_STRETCH 0x0290
#define kStretch        ((1UL << 25) | (1UL << 26))     /* enable, blend */
#define LVDS_GEN_CNTL   0x02D0
#define kLightLevel     0x0000FF00UL        /* LVDS_GEN_CNTL: the panel light's level, */
#define kLightPulse     0x00010000UL        /* its modulation */
#define kLightOn        0x00080000UL        /* and its switch */
#define kLeastLight     0x20                /* never darker than this while the light is on */
#define cscPanelLight   192                 /* private: how the ROM's backlight driver reaches a display driver */
#define kModes          4                   /* display mode IDs 1..kModes; 1 is the panel's own */
#define kFrameMs        16

static struct {
    volatile UInt8 *regs, *memory;
    RegEntryID node;
    long width, height, pitch, offset;      /* of the panel; pitch in pixels, offset of the picture in the memory */
    long mode;                              /* display mode ID in use */
    UInt32 stretchH, stretchV;              /* the scaler as Open Firmware left it */
    long depth;                             /* 8, 15 or 32 */
    UInt32 surface;
    UInt32 offsetControl, lower[8], upper[8], info[8];      /* as Open Firmware left them */
    Boolean moved[8];
    Boolean linear;
    UInt8 gamma[3][256], clut[256][3];
    InterruptServiceIDType vbl;
    TimerID timer;
    volatile Boolean running, interrupts;
    volatile long frames;
    Boolean gray;
    Boolean dark;                           /* the Power Manager has the display asleep */
    UInt32 chain, revived, offAtWake;       /* of the timer */
    AbsoluteTime lastTick;
    volatile Boolean timerSet;
    Boolean wantInterrupts;                 /* before the sleep */
    OSStatus timerError;
    /* a sleep of the whole Mac */
    RegEntryID card;                        /* the display node's parent: the PCI function */
    volatile Boolean asleep;                /* the card may be without power: nothing may touch it */
    Boolean configSaved, pictureSaved, lightWaits;
    UInt32 config[16], table[64], tableCount;
    UInt32 waitingLight[3];
    UInt32 *picture;                        /* the screen's contents during the sleep */
    UInt32 sleeps, wakes, lost, configWritten;
    Boolean enlisted;                       /* our power handler is in the Power Manager's list */
    Boolean added;                          /* as an entry of its own */
    long handlerError;
} g;

static Diag gDiag;

static struct { GammaTbl head; UInt8 more[3 * 256]; } gGammaCopy;

/* ---- the card ---- */
static UInt32 Reg(UInt32 at)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1" : "=r"(v) : "r"(g.regs + at));
    __asm__ volatile("eieio");
    return v;
}
static void SetReg(UInt32 at, UInt32 v)
{
    __asm__ volatile("stwbrx %0,0,%1" : : "r"(v), "r"(g.regs + at) : "memory");
    __asm__ volatile("eieio");
}
static void Color(long index, UInt32 r, UInt32 green, UInt32 b)
{
    SetReg(PALETTE_INDEX, (UInt32)index);
    SetReg(PALETTE_DATA, (r << 16) | (green << 8) | b);
}
/* In 256 colors the palette holds the colors; in the other depths it holds the gamma curves. */
static void LoadPalette(void)
{
    long i;
    for (i = 0; i < 256; i++)
        if (g.depth == 8) Color(i, g.gamma[0][g.clut[i][0]], g.gamma[1][g.clut[i][1]], g.gamma[2][g.clut[i][2]]);
        else Color(i, g.gamma[0][i], g.gamma[1][i], g.gamma[2][i]);
}

/* every resolution keeps the panel's row length, so a change of resolution is only the scaler's business */
static const struct { short width, height; UInt32 timing; } kResolution[kModes] = {
    { 0, 0, timingVESA_1024x768_60hz },     /* the panel itself */
    { 800, 600, timingVESA_800x600_60hz },
    { 640, 480, timingApple_640x480_67hz },
    { 512, 384, timingApple_512x384_60hz },
};
static long Width(long mode) { return mode == 1 ? g.width : kResolution[mode - 1].width; }
static long Height(long mode) { return mode == 1 ? g.height : kResolution[mode - 1].height; }
static Boolean Offered(long mode) { return mode >= 1 && mode <= kModes && Width(mode) <= g.width && Height(mode) <= g.height; }

static void Stretch(long mode)
{
    g.mode = mode;
    if (mode == 1) {
        SetReg(FP_HORZ_STRETCH, g.stretchH);
        SetReg(FP_VERT_STRETCH, g.stretchV);
    } else {
        SetReg(FP_HORZ_STRETCH, ((UInt32)(g.width / 8 - 1) << 16) | (UInt32)((Width(mode) * 4096 + g.width / 2) / g.width) | kStretch);
        SetReg(FP_VERT_STRETCH, ((UInt32)(g.height - 1) << 12) | (UInt32)((Height(mode) * 4096 + g.height / 2) / g.height) | kStretch);
    }
}

static long RowBytes(long depth) { return g.pitch * (depth == 8 ? 1 : depth == 15 ? 2 : 4); }
static char *Base(void) { return (char *)g.memory + g.offset; }

static void FillGray(long depth)
{
    UInt32 v = depth == 8 ? 0x7F7F7F7FUL : depth == 15 ? 0x3DEF3DEFUL : 0x007F7F7FUL;
    volatile UInt32 *p = (volatile UInt32 *)Base();
    long n = RowBytes(depth) / 4 * g.height;
    while (n--) *p++ = v;
    __asm__ volatile("eieio");
}

/* Open Firmware leaves the screen tiled, with a surface region that rearranges and byte swaps the
 * processor's accesses for 32 bits. Other depths need plain rows, so the tiling goes away. */
static void Swapping(long depth)
{
    SetReg(SURFACE_CNTL, (g.surface & ~kSwapFields) | (depth == 32 ? kSwap32 : depth == 15 ? kSwap16 : 0));
}

/* A region that covers the screen is moved out of the way: inside one, the region's own byte swapping rules
 * and the depth's setting in SURFACE_CNTL is ignored. The unused regions are 0 to 0x1F, so is this one then. */
static void MakeLinear(void)
{
    int n;
    if (g.linear) return;
    Swapping(g.depth);
    for (n = 0; n < 8; n++) {
        g.lower[n] = Reg(SURFACE_LOWER(n));
        g.upper[n] = Reg(SURFACE_UPPER(n));
        g.info[n] = Reg(SURFACE_INFO(n));
        g.moved[n] = g.lower[n] <= (UInt32)g.offset && (UInt32)g.offset <= g.upper[n];
        if (g.moved[n]) {
            SetReg(SURFACE_INFO(n), 0);
            SetReg(SURFACE_LOWER(n), 0);
            SetReg(SURFACE_UPPER(n), 0x1F);
        }
    }
    g.offsetControl = Reg(CRTC_OFFSET_CNTL);
    SetReg(CRTC_OFFSET_CNTL, g.offsetControl & ~kTiled);
    g.linear = true;
    FillGray(g.depth);
}

static void RestoreTiling(void)
{
    int n;
    if (!g.linear) return;
    Stretch(1);
    SetReg(CRTC_OFFSET_CNTL, g.offsetControl);
    for (n = 0; n < 8; n++)
        if (g.moved[n]) {
            SetReg(SURFACE_LOWER(n), g.lower[n]);
            SetReg(SURFACE_UPPER(n), g.upper[n]);
            SetReg(SURFACE_INFO(n), g.info[n]);
        }
    SetReg(SURFACE_CNTL, g.surface);
    g.linear = false;
}

static void SetDepth(long depth)
{
    UInt32 format = depth == 8 ? 0x200 : depth == 15 ? 0x300 : 0x600;
    g.depth = depth;
    Swapping(depth);
    FillGray(depth);
    SetReg(CRTC_GEN_CNTL, (Reg(CRTC_GEN_CNTL) & ~0xF00UL) | format);
    LoadPalette();
}

/* depth modes as the Display Manager numbers them */
static long DepthOf(long mode) { return mode == kDepthMode1 ? 8 : mode == kDepthMode2 ? 15 : mode == kDepthMode3 ? 32 : 0; }
static short ModeOf(long depth) { return depth == 8 ? kDepthMode1 : depth == 15 ? kDepthMode2 : kDepthMode3; }

/* ---- vertical blanking: a 60 Hz timer (the cursor moves on it) ---- */
static OSStatus Tick(void *p1, void *p2);
static void Schedule(void)
{
    AbsoluteTime when = AddDurationToAbsolute(kFrameMs * durationMillisecond, UpTime());
    g.timerError = SetInterruptTimer(&when, Tick, (void *)g.chain, &g.timer);
    g.timerSet = g.timerError == noErr;
}
static OSStatus Tick(void *p1, void *p2)
{
    (void)p2;
    if (!g.running || (UInt32)p1 != g.chain) return noErr;
    g.timerSet = false;
    g.frames++;
    g.lastTick = UpTime();
    if (g.interrupts && g.vbl && !g.asleep) (void)VSLDoInterruptService(g.vbl);
    Schedule();
    return noErr;
}
/* Each tick sets the next, so one that is lost, or set by a clock that has changed since, stops the cursor for good
 * (first real sleep, 2026-12-27). A new chain; what is left of the old one knows by its number that it is over. */
static void Restart(void)
{
    AbsoluteTime left;
    g.chain++;
    if (g.timerSet) (void)CancelTimer(g.timer, &left);
    g.lastTick = UpTime();
    Schedule();
}
static UInt64 Whole(AbsoluteTime t) { return ((UInt64)t.hi << 32) | t.lo; }
static void KeepTicking(void)
{
    if (Whole(UpTime()) - Whole(g.lastTick) < Whole(DurationToAbsolute(300 * durationMillisecond))) return;
    g.revived++;
    Restart();
}

/* ---- finding the card: the addresses are in the display node's parent ---- */
static OSStatus FindCard(void)
{
    RegEntryIter cookie;
    RegEntryID entry;
    Boolean done = false;
    UInt32 assigned[40], mapped[8];
    RegPropertyValueSize size = sizeof(assigned), mappedSize = sizeof(mapped);
    long i, cells, count;
    OSStatus err = paramErr;

    g.regs = g.memory = 0;
    if (RegistryEntryIDInit(&entry) != noErr || RegistryEntryIterateCreate(&cookie) != noErr) return err;
    if (RegistryEntrySearch(&cookie, kRegIterSubTrees, &entry, &done, "name", "ATY,SnowyParent", 16) == noErr && !done &&
        RegistryPropertyGet(&entry, "assigned-addresses", assigned, &size) == noErr &&
        RegistryPropertyGet(&entry, "AAPL,address", mapped, &mappedSize) == noErr) {
        cells = size / 4;
        count = mappedSize / 4;
        for (i = 0; i * 5 + 4 < cells && i < count; i++) {
            UInt32 reg = assigned[i * 5] & 0xFF, length = assigned[i * 5 + 4];
            if (reg == 0x10 && length >= 0x01000000) g.memory = (volatile UInt8 *)mapped[i];
            if (reg == 0x18 && length >= 0x1000) g.regs = (volatile UInt8 *)mapped[i];
        }
        if (g.regs && g.memory) err = noErr;
        size = sizeof(g.table);
        g.tableCount = RegistryPropertyGet(&entry, "ATY,MRT", g.table, &size) == noErr ? size / 4 : 0;
        if (RegistryEntryIDInit(&g.card) != noErr || RegistryEntryIDCopy(&entry, &g.card) != noErr) err = paramErr;
    }
    (void)RegistryEntryIterateDispose(&cookie);
    return err;
}

/* Only the built-in panel's node: the second output's node shares the same hardware. */
static Boolean IsPanel(const RegEntryID *node)
{
    char name[32];
    static const char want[] = "ATY,Snowy_A";
    RegPropertyValueSize size = sizeof(name);
    int i;
    if (RegistryPropertyGet(node, "name", name, &size) != noErr || size < sizeof(want)) return false;
    for (i = 0; i < (int)sizeof(want); i++)
        if (name[i] != want[i]) return false;
    return true;
}

static OSStatus InitVideo(const RegEntryID *node)
{
    long i, format;
    if (!IsPanel(node)) return paramErr;
    if (RegistryEntryIDInit(&g.node) != noErr || RegistryEntryIDCopy(node, &g.node) != noErr) return paramErr;
    if (FindCard() != noErr) return paramErr;

    g.width = (long)(((Reg(H_TOTAL_DISP) >> 16) & 0x1FF) + 1) * 8;
    g.height = (long)((Reg(V_TOTAL_DISP) >> 16) & 0xFFF) + 1;
    g.pitch = (long)(Reg(CRTC_PITCH) & 0x7FF) * 8;
    g.offset = (long)(Reg(CRTC_OFFSET) & 0x07FFFFFF);
    g.surface = Reg(SURFACE_CNTL);
    format = (Reg(CRTC_GEN_CNTL) >> 8) & 0xF;
    g.depth = format == 2 ? 8 : format == 3 ? 15 : 32;
    g.stretchH = Reg(FP_HORZ_STRETCH);
    g.stretchV = Reg(FP_VERT_STRETCH);
    g.mode = 1;
    if (g.pitch < g.width) return paramErr;
    for (i = 0; i < 256; i++) {
        g.gamma[0][i] = g.gamma[1][i] = g.gamma[2][i] = (UInt8)i;
        g.clut[i][0] = g.clut[i][1] = g.clut[i][2] = (UInt8)i;
    }
    g.vbl = 0;
    g.linear = false;
    g.running = g.interrupts = g.gray = g.dark = false;
    g.frames = 0;
    return noErr;
}

static OSStatus Power(UInt32 message, void *param, UInt32 refCon, RegEntryID *node);
/* Something in the system adds a "display" handler for each display before we can, and the Power Manager takes one per
 * node (WakeTest, 2026-12-27: -13006). So ours stands in front of those: the card goes off after the last of them has
 * gone to sleep and is back before the first of them wakes; either could touch it. */
typedef OSStatus (*PowerProc)(UInt32 message, void *param, UInt32 refCon, RegEntryID *node);
#define Low(a) (*(volatile UInt32 *)(a))
#define kPowerGlobals 0xD18UL
#define kMaxHandlers 4
static struct { UInt32 entry; PowerProc original; Boolean slept; } gBehind[kMaxHandlers];
static int gBehindCount;

static Boolean Sane(UInt32 a) { return a >= 0x3000 && a < 0x80000000UL && !(a & 3); }
static Boolean SaneCode(UInt32 a) { return Sane(a) || (a >= 0xFFC00000UL && !(a & 3)); }

/* Puts Power in front of every display handler that is there now; harmless to repeat. */
static void Adopt(void)
{
    UInt32 globals = Low(kPowerGlobals), e, mine = Low((UInt32)Power);
    int n, k;
    if (!Sane(globals)) return;
    for (e = Low(globals + 0x308), n = 0; Sane(e) && n < 64; e = Low(e), n++) {
        const char *type = (const char *)(e + 0x28), *want = "display";
        UInt32 proc = Low(e + 4);
        for (k = 0; k < 8 && type[k] == want[k]; k++) {}
        if (k < 8 || proc == (UInt32)Power || (Low(e + 8) & 1) || !SaneCode(proc) || !SaneCode(Low(proc))) continue;
        if (gBehindCount == kMaxHandlers) break;
        /* a copy of this driver that was replaced: its record of the card is not ours, so it is left out */
        for (k = 0; k < 8 && Low(Low(proc) + 4 * k) == Low(mine + 4 * k); k++) {}
        gBehind[gBehindCount].entry = e;
        gBehind[gBehindCount].original = k == 8 ? 0 : (PowerProc)proc;
        gBehind[gBehindCount].slept = false;
        gBehindCount++;
        Low(e + 4) = (UInt32)Power;
    }
}

static void GiveBack(void)
{
    int i;
    for (i = 0; i < gBehindCount; i++)
        if (Low(gBehind[i].entry + 4) == (UInt32)Power && gBehind[i].original) Low(gBehind[i].entry + 4) = (UInt32)gBehind[i].original;
    gBehindCount = 0;
}

/* The display opens early in startup. Until the Power Manager has its globals, adding a handler would write to low
 * memory: tried again at each Control call. */
static void Enlist(void)
{
    if (g.enlisted) return;
    g.handlerError = 1;
    if (!Sane(Low(kPowerGlobals))) return;
    Adopt();
    if (gBehindCount == 0) {
        g.handlerError = AddDevicePowerHandler(&g.node, Power, 0, "display");
        g.added = g.handlerError == noErr;
    } else g.handlerError = noErr;
    g.enlisted = g.handlerError == noErr;
}

static OSStatus OpenVideo(void)
{
    if (g.running) return noErr;
    MakeLinear();
    if (VSLNewInterruptService(&g.node, kVBLInterruptServiceType, &g.vbl) != noErr) g.vbl = 0;
    g.running = g.interrupts = true;
    Restart();
    Enlist();
    return noErr;
}

static OSStatus CloseVideo(void)
{
    AbsoluteTime remaining;
    if (!g.running) return noErr;
    g.running = g.interrupts = false;
    (void)CancelTimer(g.timer, &remaining);
    if (g.vbl) (void)VSLDisposeInterruptService(g.vbl);
    g.vbl = 0;
    GiveBack();
    if (g.added) (void)RemoveDevicePowerHandler(&g.node);
    g.enlisted = g.added = false;
    RestoreTiling();
    return noErr;
}

/* ---- color tables ---- */
static void LoadGamma(const GammaTbl *table)
{
    long c, i;
    if (table && table->gDataWidth == 8 && table->gDataCnt == 256 && (table->gChanCnt == 1 || table->gChanCnt == 3)) {
        const UInt8 *data = (const UInt8 *)table->gFormulaData + table->gFormulaSize;
        for (c = 0; c < 3; c++)
            for (i = 0; i < 256; i++) g.gamma[c][i] = data[(table->gChanCnt == 3 ? c * 256 : 0) + i];
    } else {
        for (c = 0; c < 3; c++)
            for (i = 0; i < 256; i++) g.gamma[c][i] = (UInt8)i;
    }
    LoadPalette();
}

static GammaTbl *CopyGamma(void)
{
    UInt8 *data = (UInt8 *)gGammaCopy.head.gFormulaData;
    long c, i;
    gGammaCopy.head.gVersion = 0;
    gGammaCopy.head.gType = 0;
    gGammaCopy.head.gFormulaSize = 0;
    gGammaCopy.head.gChanCnt = 3;
    gGammaCopy.head.gDataCnt = 256;
    gGammaCopy.head.gDataWidth = 8;
    for (c = 0; c < 3; c++)
        for (i = 0; i < 256; i++) data[c * 256 + i] = g.gamma[c][i];
    return &gGammaCopy.head;
}

/* csStart < 0: each entry says its own index; else entries csStart..csStart+csCount */
static OSStatus PutEntries(const VDSetEntryRecord *r, Boolean direct)
{
    long i;
    if (!r->csTable || direct != (g.depth != 8)) return controlErr;
    for (i = 0; i <= r->csCount; i++) {
        const ColorSpec *c = &r->csTable[i];
        long at = r->csStart < 0 ? c->value : r->csStart + i;
        UInt32 red = c->rgb.red >> 8, green = c->rgb.green >> 8, blue = c->rgb.blue >> 8;
        if (at < 0 || at > 255) return controlErr;
        if (!direct) {
            g.clut[at][0] = (UInt8)red; g.clut[at][1] = (UInt8)green; g.clut[at][2] = (UInt8)blue;
            Color(at, g.gamma[0][red], g.gamma[1][green], g.gamma[2][blue]);
        } else if (g.depth == 15 && r->csCount <= 31) {     /* 32 levels, each covering 8 of the palette */
            long k;
            for (k = 0; k < 8 && at < 32; k++) Color(at * 8 + k, g.gamma[0][red], g.gamma[1][green], g.gamma[2][blue]);
        } else {
            Color(at, g.gamma[0][red], g.gamma[1][green], g.gamma[2][blue]);
        }
    }
    return noErr;
}

/* ---- what was asked, for DriverCheck ---- */
static unsigned long Packed(const RGBColor *c)
{
    return ((unsigned long)(c->red >> 8) << 16) | (c->green & 0xFF00) | (c->blue >> 8);
}
static void Note(short code, const void *p)
{
    DiagRecord *d = &gDiag.record[gDiag.calls++ % kDiagSlots];
    d->code = code;
    d->depth = (short)g.depth;
    d->a = d->b = 0;
    d->s0 = d->s1 = d->s2 = 0;
    if (code == cscSetEntries || code == cscDirectSetEntries) {
        const VDSetEntryRecord *r = p;
        d->a = r->csStart;
        d->b = r->csCount;
        if (r->csTable && r->csCount >= 0 && r->csCount <= 255) {
            d->s0 = Packed(&r->csTable[0].rgb);
            d->s1 = Packed(&r->csTable[r->csCount / 2].rgb);
            d->s2 = Packed(&r->csTable[r->csCount].rgb);
        }
    } else if (code == cscSetGamma) {
        const GammaTbl *t = (const GammaTbl *)((const VDGammaRecord *)p)->csGTable;
        if (t) {
            d->a = ((long)t->gChanCnt << 16) | (UInt16)t->gDataCnt;
            d->b = ((long)t->gDataWidth << 16) | (UInt16)t->gFormulaSize;
            if (t->gDataWidth == 8 && t->gDataCnt == 256) {
                const UInt8 *data = (const UInt8 *)t->gFormulaData + t->gFormulaSize;
                long last = t->gChanCnt == 3 ? 2 : 0;
                d->s0 = ((unsigned long)data[0] << 16) | ((unsigned long)data[128] << 8) | data[255];
                d->s1 = ((unsigned long)data[last / 2 * 256] << 16) | ((unsigned long)data[last / 2 * 256 + 128] << 8) | data[last / 2 * 256 + 255];
                d->s2 = ((unsigned long)data[last * 256] << 16) | ((unsigned long)data[last * 256 + 128] << 8) | data[last * 256 + 255];
            }
        }
    } else if (code == cscSetMode) {
        d->a = ((const VDPageInfo *)p)->csMode;
    } else if (code == cscSwitchMode) {
        d->a = ((const VDSwitchInfoRec *)p)->csMode;
        d->b = (long)((const VDSwitchInfoRec *)p)->csData;
    } else if (p && code == cscSetSync) {
        d->a = ((const VDSyncInfoRec *)p)->csMode;
        d->b = ((const VDSyncInfoRec *)p)->csFlags;
    } else if (p && code == cscSetPowerState) {
        d->a = (long)((const VDPowerStateRec *)p)->powerState;
    } else if (p && code == cscPanelLight) {
        d->a = ((const long *)p)[0];
        d->b = ((const long *)p)[1];
    }
}

/* Only the light changes: the panel keeps its power and its picture (checked with LightTest). The level stays
 * in the register while the light is off. */
typedef struct { UInt32 state, level, unused; } PanelLight;     /* state 0 is off, 7 on; level 0 to 255 */
static void SetLight(const PanelLight *to)
{
    UInt32 v = Reg(LVDS_GEN_CNTL) & ~(kLightPulse | kLightOn);
    if (to->state != 0) {
        UInt32 level = to->level > 255 ? 255 : to->level < kLeastLight ? kLeastLight : to->level;
        v = (v & ~kLightLevel) | (level << 8) | kLightPulse | kLightOn;
        g.dark = false;         /* a brightness key always brings the light back */
    }
    SetReg(LVDS_GEN_CNTL, v);
}
/* display sleep: the light goes off, and comes back as it was */
static void SetDark(Boolean dark)
{
    UInt32 v = Reg(LVDS_GEN_CNTL);
    if (dark == g.dark) return;
    g.dark = dark;
    SetReg(LVDS_GEN_CNTL, dark ? v & ~(kLightPulse | kLightOn) : v | kLightPulse | kLightOn);
}
static OSStatus SetSync(const VDSyncInfoRec *s)
{
    UInt8 lines = s->csMode, which = s->csFlags;
    if (which == 0 && lines == 0) which = kDPMSSyncMask;        /* the older way to ask for all of them */
    if (!(which & kDPMSSyncMask)) return noErr;
    SetDark((lines & which & kDPMSSyncMask) != 0);
    return noErr;
}

/* ---- the whole Mac's sleep ---- */
static long PictureWords(long depth) { return RowBytes(depth) / 4 * g.height; }
static void MakeRoom(void)
{
    if (!g.picture) g.picture = PoolAllocateResident((ByteCount)PictureWords(32) * 4, false);
}

static void GoToSleep(void)
{
    volatile UInt32 *from = (volatile UInt32 *)Base();
    long i, n = PictureWords(g.depth);
    if (g.asleep) return;
    g.asleep = true;
    g.lightWaits = false;
    g.sleeps++;
    MakeRoom();
    g.pictureSaved = g.picture != 0;
    if (g.pictureSaved) for (i = 0; i < n; i++) g.picture[i] = from[i];
    g.configSaved = true;
    for (i = 0; i < 16; i++)
        if (ExpMgrConfigReadLong(&g.card, (LogicalAddress)(i * 4), &g.config[i]) != noErr) g.configSaved = false;
    RadeonSleep(g.regs);
}

/* The PCI settings first: until they are back the card does not answer, and touching it would hang the Mac.
 * On any doubt the card is left alone: the screen stays dark, the Mac goes on. */
static Boolean ConfigBack(void)
{
    static const UInt8 order[] = { 3, 4, 5, 6, 7, 8, 9, 12, 13, 15, 1 };
    UInt32 v = 0;
    int k;
    g.configWritten = 0;
    if (!g.configSaved || ExpMgrConfigReadLong(&g.card, (LogicalAddress)0, &v) != noErr || v != g.config[0]) return false;
    for (k = 0; k < (int)sizeof(order); k++) {
        int i = order[k];
        UInt32 mask = i == 1 || i == 3 ? 0xFFFF : 0xFFFFFFFF;       /* not the status bits, not the self-test */
        if (ExpMgrConfigReadLong(&g.card, (LogicalAddress)(i * 4), &v) != noErr) return false;
        if ((v & mask) == (g.config[i] & mask)) continue;
        if (ExpMgrConfigWriteLong(&g.card, (LogicalAddress)(i * 4), g.config[i] & mask) != noErr) return false;
        g.configWritten++;
    }
    if (ExpMgrConfigReadLong(&g.card, (LogicalAddress)4, &v) != noErr || !(v & 2)) return false;
    for (k = 4; k <= 6; k++)
        if (ExpMgrConfigReadLong(&g.card, (LogicalAddress)(k * 4), &v) != noErr || v != g.config[k]) return false;
    return true;
}

static Boolean WakeUp(Boolean restart)
{
    volatile UInt32 *to = (volatile UInt32 *)Base();
    long i, n = PictureWords(g.depth);
    Boolean lost;
    UInt32 v;
    if (!g.asleep || !ConfigBack()) return false;
    lost = RadeonLostPower();
    if (lost) g.lost++;
    lost = lost || restart;
    if (!RadeonWake(g.memory, g.table, (int)g.tableCount, lost)) return false;
    if (lost) {
        if (g.pictureSaved) for (i = 0; i < n; i++) to[i] = g.picture[i];
        else FillGray(g.depth);
        __asm__ volatile("eieio");
        LoadPalette();
    }
    RadeonLight();
    g.asleep = false;
    v = Reg(LVDS_GEN_CNTL);
    SetReg(LVDS_GEN_CNTL, g.dark ? v & ~(kLightPulse | kLightOn) : v | kLightPulse | kLightOn);
    if (g.lightWaits) SetLight((const PanelLight *)g.waitingLight);
    g.wakes++;
    return true;
}

static OSStatus Power(UInt32 message, void *param, UInt32 refCon, RegEntryID *node)
{
    PowerProc original = 0;
    OSStatus err = noErr;
    int i, me = -1;
    for (i = 0; i < gBehindCount; i++) if (gBehind[i].entry == (UInt32)node - 0x14) me = i;
    if (me >= 0) original = gBehind[me].original;
    switch (message) {
    case kSleepRequest:                     /* everyone is asked before anyone sleeps */
        Adopt();
        for (i = 0; i < gBehindCount; i++) gBehind[i].slept = false;
        g.wantInterrupts = g.interrupts;
        MakeRoom();
        UsbWakePrepare(true, NULL);
        return original ? original(message, param, refCon, node) : noErr;
    case kSleepDemand:
        UsbWakePrepare(true, NULL);
        if (original) err = original(message, param, refCon, node);
        if (me >= 0) gBehind[me].slept = true;
        for (i = 0; i < gBehindCount && gBehind[i].slept; i++) {}
        if (i == gBehindCount) GoToSleep();
        return err;
    case kSleepWakeUp:
        for (i = 0; i < gBehindCount; i++) gBehind[i].slept = false;
        if (WakeUp(false)) {
            if (g.wantInterrupts && !g.interrupts) { g.offAtWake++; g.interrupts = true; }
            Restart();
        }
        err = original ? original(message, param, refCon, node) : noErr;
        if (!g.asleep) KeepTicking();
        return err;
    case kSleepRevoke:
        return original ? original(message, param, refCon, node) : noErr;
    default:
        return original ? original(message, param, refCon, node) : kPowerMgtMessageNotHandled;
    }
}

/* While the card sleeps, requests are remembered or let go; none may reach it. */
static OSStatus WhileAsleep(short code, const void *p)
{
    if (code == cscPanelLight && p) {
        g.waitingLight[0] = ((const UInt32 *)p)[0];
        g.waitingLight[1] = ((const UInt32 *)p)[1];
        g.lightWaits = true;
    } else if (code == cscSetPowerState && p) {
        g.dark = ((const VDPowerStateRec *)p)->powerState != kAVPowerOn;
    } else if (code == cscSetInterrupt && p) {
        g.interrupts = !((const VDFlagRecord *)p)->csMode;
    } else if (code == cscSetMode || code == cscSwitchMode) {
        return controlErr;
    }
    return noErr;
}

static OSStatus Cycle(SleepCycle *c)
{
    if (!c || g.asleep) return paramErr;
    GoToSleep();
    (void)DelayForHardware(DurationToAbsolute(500 * durationMillisecond));
    c->woke = WakeUp(c->restart != 0);
    c->pictureKept = g.pictureSaved;
    c->configRead = g.configSaved;
    c->configWritten = g.configWritten;
    c->different = c->woke ? RadeonCompare(c->first, kDifferences) : -1;
    return noErr;
}

static OSStatus Report(SleepReport *r)
{
    int i;
    if (!r) return paramErr;
    r->handlerError = g.handlerError;
    r->tableCount = (long)g.tableCount;
    for (i = 0; i < 8; i++) r->table[i] = g.table[i];
    for (i = 0; i < 16; i++)
        if (ExpMgrConfigReadLong(&g.card, (LogicalAddress)(i * 4), &r->config[i]) != noErr) r->config[i] = 0xEEEEEEEE;
    r->sleeps = g.sleeps;
    r->wakes = g.wakes;
    r->lost = g.lost;
    r->frames = g.frames;
    r->interrupts = g.interrupts;
    r->timerError = (UInt32)g.timerError;
    r->revived = g.revived;
    r->offAtWake = g.offAtWake;
    UsbWakePrepare(false, &r->usb);
    r->behind = gBehindCount;
    for (i = 0; i < kMaxHandlers; i++) {
        UInt32 proc = i < gBehindCount ? (UInt32)gBehind[i].original : 0;
        r->other[i].proc = proc;
        r->other[i].code = proc ? Low(proc) : 0;
        r->other[i].refCon = i < gBehindCount ? Low(gBehind[i].entry + 0xC) : 0;
        r->other[i].ours = i < gBehindCount && RegistryEntryIDCompare((RegEntryID *)(gBehind[i].entry + 0x14), &g.node);
        { int k; for (k = 0; k < 8; k++) r->other[i].words[k] = proc ? Low(Low(proc) + 4 * k) : 0; }
    }
    return noErr;
}

/* ---- Control and Status ---- */
static OSStatus DoControl(short code, void *p)
{
    Note(code, p);
    if (g.asleep) return WhileAsleep(code, p);
    if (g.running) { Enlist(); KeepTicking(); }
    switch (code) {
    case kSleepCycleCode:
        return Cycle(p);
    case cscKillIO:
        return noErr;
    case cscSetMode: {
        VDPageInfo *v = p;
        long depth = DepthOf(v->csMode);
        if (!depth || v->csPage != 0) return paramErr;
        if (depth != g.depth) SetDepth(depth);
        v->csBaseAddr = Base();
        return noErr;
    }
    case cscSwitchMode: {
        VDSwitchInfoRec *v = p;
        long depth = DepthOf(v->csMode);
        if (!depth || !Offered((long)v->csData) || v->csPage != 0) return paramErr;
        if (depth != g.depth) SetDepth(depth);
        if ((long)v->csData != g.mode) {
            FillGray(g.depth);
            Stretch((long)v->csData);
        }
        v->csBaseAddr = Base();
        return noErr;
    }
    case cscSetEntries:
        return PutEntries(p, false);
    case cscDirectSetEntries:
        return PutEntries(p, true);
    case cscSetGamma:
        LoadGamma((const GammaTbl *)((VDGammaRecord *)p)->csGTable);
        return noErr;
    case cscGrayPage:
        if (((VDPageInfo *)p)->csPage != 0) return paramErr;
        FillGray(g.depth);
        return noErr;
    case cscSetGray:
        g.gray = ((VDGrayRecord *)p)->csMode != 0;
        return noErr;
    case cscSetInterrupt:
        g.interrupts = !((VDFlagRecord *)p)->csMode;
        return noErr;
    case cscSavePreferredConfiguration:
        return noErr;
    case cscPanelLight:
        if (!p) return paramErr;
        SetLight(p);
        return noErr;
    case cscSetSync:
        if (!p) return paramErr;
        return SetSync(p);
    case cscSetPowerState:
        if (!p) return paramErr;
        SetDark(((VDPowerStateRec *)p)->powerState != kAVPowerOn);
        ((VDPowerStateRec *)p)->powerFlags = 0;
        return noErr;
    default:
        return controlErr;
    }
}

static OSStatus DoStatus(short code, void *p)
{
    switch (code) {
    case kSleepReportCode:
        return g.asleep ? statusErr : Report(p);
    case kDiagCode: {
        Diag *to = *(Diag **)&p;
        if (g.asleep) return statusErr;
        gDiag.genControl = Reg(CRTC_GEN_CNTL);
        gDiag.surfaceControl = Reg(SURFACE_CNTL);
        gDiag.offsetControl = Reg(CRTC_OFFSET_CNTL);
        gDiag.surfaceInfo7 = Reg(SURFACE_INFO(7));
        gDiag.depth = (short)g.depth;
        {
            const UInt8 *from = (const UInt8 *)&gDiag;
            UInt8 *out = (UInt8 *)to;
            long i;
            for (i = 0; i < (long)sizeof(Diag); i++) out[i] = from[i];
        }
        return noErr;
    }
    case cscGetSync: {
        VDSyncInfoRec *v = p;
        v->csMode = v->csMode == 0xFF || g.dark ? kDPMSSyncMask : 0;    /* 0xFF asks what can be done */
        v->csFlags = 0;
        return noErr;
    }
    case cscGetPowerState:
        ((VDPowerStateRec *)p)->powerState = g.dark ? kAVPowerStandby : kAVPowerOn;
        ((VDPowerStateRec *)p)->powerFlags = 0;
        return noErr;
    case cscPanelLight:         /* asked once: does this driver control the light? */
        return noErr;
    case cscGetMode: {
        VDPageInfo *v = p;
        v->csMode = ModeOf(g.depth); v->csPage = 0; v->csBaseAddr = Base();
        return noErr;
    }
    case cscGetCurMode:
    case cscGetPreferredConfiguration: {
        VDSwitchInfoRec *v = p;
        v->csMode = ModeOf(g.depth); v->csData = g.mode; v->csPage = 0; v->csBaseAddr = Base();
        return noErr;
    }
    case cscGetEntries: {
        VDSetEntryRecord *v = p;
        long i;
        if (!v->csTable) return paramErr;
        for (i = 0; i <= v->csCount; i++) {
            ColorSpec *c = &v->csTable[i];
            long at = v->csStart < 0 ? c->value : v->csStart + i;
            if (at < 0 || at > 255) return paramErr;
            c->rgb.red = (UInt16)(g.clut[at][0] * 0x101);
            c->rgb.green = (UInt16)(g.clut[at][1] * 0x101);
            c->rgb.blue = (UInt16)(g.clut[at][2] * 0x101);
        }
        return noErr;
    }
    case cscGetPages:
        ((VDPageInfo *)p)->csPage = 1;
        return noErr;
    case cscGetBaseAddr:
        if (((VDPageInfo *)p)->csPage != 0) return paramErr;
        ((VDPageInfo *)p)->csBaseAddr = Base();
        return noErr;
    case cscGetGray:
        ((VDGrayRecord *)p)->csMode = g.gray;
        return noErr;
    case cscGetInterrupt:
        ((VDFlagRecord *)p)->csMode = !g.interrupts;
        return noErr;
    case cscGetGamma:
        ((VDGammaRecord *)p)->csGTable = (Ptr)CopyGamma();
        return noErr;
    case cscGetConnection: {
        VDDisplayConnectInfoRec *v = p;
        v->csDisplayType = kPanelConnect;
        v->csConnectTaggedType = 0;
        v->csConnectTaggedData = 0;
        v->csConnectFlags = (1 << kAllModesValid) | (1 << kAllModesSafe);
        v->csDisplayComponent = 0;
        return noErr;
    }
    case cscGetModeTiming: {
        VDTimingInfoRec *v = p;
        if (!Offered((long)v->csTimingMode)) return paramErr;
        v->csTimingFormat = kDeclROMtables;
        v->csTimingData = kResolution[v->csTimingMode - 1].timing;
        v->csTimingFlags = (1 << kModeValid) | (1 << kModeSafe) | (v->csTimingMode == 1 ? 1 << kModeDefault : 0);
        return noErr;
    }
    case cscGetNextResolution: {
        VDResolutionInfoRec *v = p;
        UInt32 previous = (UInt32)v->csPreviousDisplayModeID;
        long next;
        if (previous == (UInt32)kDisplayModeIDFindFirstResolution) next = 1;
        else if (previous == (UInt32)kDisplayModeIDCurrent) next = g.mode;
        else if (previous >= 1 && previous <= kModes) next = (long)previous + 1;
        else return paramErr;
        while (next <= kModes && !Offered(next)) next++;
        if (next > kModes) {
            v->csDisplayModeID = kDisplayModeIDNoMoreResolutions;
        } else {
            v->csDisplayModeID = next;
            v->csHorizontalPixels = Width(next);
            v->csVerticalLines = Height(next);
            v->csRefreshRate = 60L << 16;
            v->csMaxDepthMode = kDepthMode3;
        }
        return noErr;
    }
    case cscGetVideoParameters: {
        VDVideoParametersInfoRec *v = p;
        VPBlock *b = (VPBlock *)v->csVPBlockPtr;
        long depth = DepthOf(v->csDepthMode);
        if (!depth || !Offered((long)v->csDisplayModeID)) return paramErr;
        b->vpBaseOffset = 0;
        b->vpRowBytes = (short)RowBytes(depth);
        b->vpBounds.top = 0; b->vpBounds.left = 0;
        b->vpBounds.bottom = (short)Height((long)v->csDisplayModeID);
        b->vpBounds.right = (short)Width((long)v->csDisplayModeID);
        b->vpVersion = 0; b->vpPackType = 0; b->vpPackSize = 0;
        b->vpHRes = 0x00480000; b->vpVRes = 0x00480000;
        b->vpPlaneBytes = 0;
        b->vpPixelType = depth == 8 ? 0 : 16;
        b->vpPixelSize = (short)(depth == 15 ? 16 : depth);
        b->vpCmpCount = depth == 8 ? 1 : 3;
        b->vpCmpSize = depth == 15 ? 5 : 8;
        v->csPageCount = 1;
        v->csDeviceType = depth == 8 ? clutType : directType;
        return noErr;
    }
    case cscSupportsHardwareCursor:
        ((VDSupportsHardwareCursorRec *)p)->csSupportsHardwareCursor = 0;
        return noErr;
    default:
        return statusErr;
    }
}

#ifndef SNOWY_IN_APPLICATION
DriverDescription TheDriverDescription = {
    kTheDescriptionSignature,
    kInitialDriverDescriptor,
    { "\pATY,Snowy", { 1, 0, developStage, 1 } },
    { kDriverIsOpenedUponLoad | kDriverIsUnderExpertControl, "\p.Display_Snowy" },
    { 1, { { kServiceCategoryNdrvDriver, kNdrvTypeIsVideo, { 1, 0, developStage, 1 } } } }
};

static OSStatus DriverGestaltCall(DriverGestaltParam *pb)
{
    switch (pb->driverGestaltSelector) {
    case kdgSync:               pb->driverGestaltResponse = 1; break;
    case kdgVersion:            pb->driverGestaltResponse = 0x01004001; break;
    case kdgDeviceType:         pb->driverGestaltResponse = 'disp'; break;
    case kdgInterface:          pb->driverGestaltResponse = 'pci '; break;
    case kdgSupportsSwitching:
    case kdgSupportsPowerCtl:   pb->driverGestaltResponse = 0; break;
    default:                    return statusErr;
    }
    return noErr;
}

OSStatus DoDriverIO(AddressSpaceID space, IOCommandID id, IOCommandContents contents,
                    IOCommandCode code, IOCommandKind kind)
{
    OSStatus err;
    (void)space;
    switch (code) {
    case kInitializeCommand:    err = InitVideo(&contents.initialInfo->deviceEntry); break;
    case kReplaceCommand:       err = InitVideo(&contents.replaceInfo->deviceEntry); break;
    case kFinalizeCommand:
    case kSupersededCommand:    err = CloseVideo(); break;
    case kOpenCommand:          err = OpenVideo(); break;
    case kCloseCommand:         err = noErr; break;      /* the screen stays in use */
    case kKillIOCommand:        err = noErr; break;
    case kControlCommand: {
        CntrlParam *pb = (CntrlParam *)contents.pb;
        err = DoControl(pb->csCode, *(void **)pb->csParam);
        break;
    }
    case kStatusCommand: {
        CntrlParam *pb = (CntrlParam *)contents.pb;
        err = pb->csCode == kDriverGestaltCode ? DriverGestaltCall((DriverGestaltParam *)pb)
                                               : DoStatus(pb->csCode, *(void **)pb->csParam);
        break;
    }
    default:                    err = paramErr; break;
    }
    if (kind & kImmediateIOCommandKind) return err;
    return IOCommandIsComplete(id, (OSErr)err);
}
#endif
