/* SPDX-License-Identifier: GPL-2.0
 *
 * radeonwake.c: starts the iBook G4's Radeon (RV350 family, ATY,SnowyParent) again after a sleep that cut its power.
 *
 * Derived from Linux drivers/video/fbdev/aty/radeon_pm.c and radeon_base.c (v6.12):
 *	Copyright 2003,2004 Ben. Herrenschmidt <benh@kernel.crashing.org>
 *	Copyright 2004 Paul Mackerras <paulus@samba.org>
 *	Copyright 2000 Ani Joshi <ajoshi@kernel.crashing.org>
 * Changed for Mac OS 9 in December 2026, with the help of Claude (Anthropic): only this family; the registers of the
 * picture are saved as they are instead of being computed; every wait has an end; MC_READ_CNTL_CD and HDP_DEBUG no
 * longer share one place in the saved registers.
 *
 * This file, and a driver built with it, are under the GPL, version 2. The rest of the driver is MIT.
 */
#include <DriverServices.h>
#include "radeonregs.h"
#include "radeonwake.h"

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static volatile UInt8 *gRegs;

/* ---- access ---- */
static UInt32 INREG(UInt32 at)
{
    UInt32 v;
    __asm__ volatile("lwbrx %0,0,%1\n\teieio" : "=r"(v) : "r"(gRegs + at) : "memory");
    return v;
}
static void OUTREG(UInt32 at, UInt32 v)
{
    __asm__ volatile("stwbrx %0,0,%1\n\teieio" : : "r"(v), "r"(gRegs + at) : "memory");
}
static void OUTREG8(UInt32 at, UInt8 v)
{
    gRegs[at] = v;
    __asm__ volatile("eieio" : : : "memory");
}
static UInt32 INPLL(UInt32 at)
{
    OUTREG8(CLOCK_CNTL_INDEX, (UInt8)(at & 0x3F));
    return INREG(CLOCK_CNTL_DATA);
}
static void OUTPLL(UInt32 at, UInt32 v)
{
    OUTREG8(CLOCK_CNTL_INDEX, (UInt8)((at & 0x3F) | PLL_WR_EN));
    OUTREG(CLOCK_CNTL_DATA, v);
}
static void PLLBits(UInt32 at, UInt32 clear, UInt32 set) { OUTPLL(at, (INPLL(at) & ~clear) | set); }
static UInt32 INMC(UInt32 at)
{
    OUTREG(MC_IND_INDEX, at);
    return INREG(MC_IND_DATA);
}
static void OUTMC(UInt32 at, UInt32 v)
{
    OUTREG(MC_IND_INDEX, at | MC_IND_INDEX__MC_IND_WR_EN);
    OUTREG(MC_IND_DATA, v);
}
static void Ms(long ms) { (void)DelayForHardware(DurationToAbsolute(ms * durationMillisecond)); }

/* ---- what is saved ---- */
enum {  /* clocks */
    P_PLL_PWRMGT, P_CLK_PWRMGT, P_MCLK, P_SCLK, P_CLK_PIN, P_VCLK_ECP, P_PIXCLKS, P_MCLK_MISC, P_P2PLL, P_SCLK_MORE,
    P_SSPLL, P_SSPLL_REF, P_SSPLL_DIV, P_SS_INT, P_SS_TST, P_MPLL, P_SPLL, P_MPLL_AUX, P_SPLL_AUX, P_M_SPLL_DIV,
    P_P2PLL_REF, P_PPLL_DIV0, P_PPLL_DIV1, P_PPLL_DIV2, P_PPLL_DIV3, P_PPLL, P_PPLL_REF, P_MDLL_RDCKA, P_SCLK2,
    P_HTOTAL, P_P2PLL_DIV0, P_HTOTAL2, P_COUNT
};
static const UInt8 kPLL[P_COUNT] = {
    PLL_PWRMGT_CNTL, CLK_PWRMGT_CNTL, MCLK_CNTL, SCLK_CNTL, CLK_PIN_CNTL, VCLK_ECP_CNTL, PIXCLKS_CNTL, MCLK_MISC,
    P2PLL_CNTL, SCLK_MORE_CNTL, pllSSPLL_CNTL, pllSSPLL_REF_DIV, pllSSPLL_DIV_0, pllSS_INT_CNTL, pllSS_TST_CNTL,
    pllMPLL_CNTL, pllSPLL_CNTL, pllMPLL_AUX_CNTL, pllSPLL_AUX_CNTL, pllM_SPLL_REF_FB_DIV, pllP2PLL_REF_DIV,
    pllPPLL_DIV_0, pllPPLL_DIV_1, pllPPLL_DIV_2, pllPPLL_DIV_3, pllPPLL_CNTL, pllPPLL_REF_DIV, pllMDLL_RDCKA,
    pllSCLK_CNTL2, pllHTOTAL_CNTL, pllP2PLL_DIV_0, pllHTOTAL2_CNTL
};
enum {  /* registers with a place of their own in the sequence */
    R_DISP_MISC, R_LVDS_GEN, R_LVDS_PLL, R_BUS1, R_AGP, R_GPIOPAD_A, R_GPIOPAD_EN, R_GPIOPAD_MASK, R_FB_LOC, R_BASE,
    R_AGP_LOC, R_BASE2, R_SDRAM_MODE, R_BUS, R_RBBM, R_DAC, R_HOST_PATH, R_MPP_TB, R_FCP, R_REFRESH, R_MC, R_GFX_LAT,
    R_MISC_LAT, R_TIMING, R_READ_AB, R_IOPAD, R_OE_AB, R_MC_DEBUG, R_PAMAC0, R_PAMAC1, R_PAMAC2, R_PAD_MISC, R_FW,
    R_OV0_BASE, R_FP_GEN, R_FP2_GEN, R_DISP_OUTPUT, R_GRPH, R_GRPH2, R_HDP_DEBUG, R_MEMSIZE, R_TV_DAC, R_DAC2,
    R_DAC_MACRO, R_CLOCK_INDEX, R_COUNT
};
static const UInt16 kReg[R_COUNT] = {
    DISP_MISC_CNTL, LVDS_GEN_CNTL, LVDS_PLL_CNTL, BUS_CNTL1, AGP_CNTL, GPIOPAD_A, GPIOPAD_EN, GPIOPAD_MASK,
    MC_FB_LOCATION, DISPLAY_BASE_ADDR, MC_AGP_LOCATION, CRTC2_DISPLAY_BASE_ADDR, MEM_SDRAM_MODE_REG, BUS_CNTL,
    RBBM_CNTL, DAC_CNTL, HOST_PATH_CNTL, MPP_TB_CONFIG, FCP_CNTL, MEM_REFRESH_CNTL, MC_CNTL, MC_INIT_GFX_LAT_TIMER,
    MC_INIT_MISC_LAT_TIMER, MC_TIMING_CNTL, MC_READ_CNTL_AB, MC_IOPAD_CNTL, MC_CHIP_IO_OE_CNTL_AB, MC_DEBUG,
    PAMAC0_DLY_CNTL, PAMAC1_DLY_CNTL, PAMAC2_DLY_CNTL, PAD_CTLR_MISC, FW_CNTL, OV0_BASE_ADDR, FP_GEN_CNTL,
    FP2_GEN_CNTL, DISP_OUTPUT_CNTL, GRPH_BUFFER_CNTL, GRPH2_BUFFER_CNTL, HDP_DEBUG, CNFG_MEMSIZE, TV_DAC_CNTL,
    DAC_CNTL2, DAC_MACRO_CNTL, CLOCK_CNTL_INDEX
};
enum {
    M_WR_LAT, M_IMP, M_C0, M_C1, M_D0, M_D1, M_BIST3, M_A0, M_A1, M_B0, M_B1, M_DEBUG, M_DLL, M_IMP0, M_ELPIDA,
    M_READ_CD, M_COUNT
};
static const UInt8 kMC[M_COUNT] = {
    ixR300_MC_MC_INIT_WR_LAT_TIMER, ixR300_MC_IMP_CNTL, ixR300_MC_CHP_IO_CNTL_C0, ixR300_MC_CHP_IO_CNTL_C1,
    ixR300_MC_CHP_IO_CNTL_D0, ixR300_MC_CHP_IO_CNTL_D1, ixR300_MC_BIST_CNTL_3, ixR300_MC_CHP_IO_CNTL_A0,
    ixR300_MC_CHP_IO_CNTL_A1, ixR300_MC_CHP_IO_CNTL_B0, ixR300_MC_CHP_IO_CNTL_B1, ixR300_MC_DEBUG_CNTL,
    ixR300_MC_DLL_CNTL, ixR300_MC_IMP_CNTL_0, ixR300_MC_ELPIDA_CNTL, ixR300_MC_READ_CNTL_CD
};
/* The picture: timings, scaler, position. Put back last, in this order; the two CRTCs' control words close it. */
static const UInt16 kPicture[] = {
    CRTC_H_TOTAL_DISP, CRTC_H_SYNC_STRT_WID, CRTC_V_TOTAL_DISP, CRTC_V_SYNC_STRT_WID, CRTC_OFFSET, CRTC_OFFSET_CNTL,
    CRTC_PITCH, FP_CRTC_H_TOTAL_DISP, FP_CRTC_V_TOTAL_DISP, FP_H_SYNC_STRT_WID, FP_V_SYNC_STRT_WID, FP_HORZ_STRETCH,
    FP_VERT_STRETCH, TMDS_TRANSMITTER_CNTL, TMDS_CNTL, DISP_PWR_MAN, DISP_HW_DEBUG,
    CRTC2_H_TOTAL_DISP, CRTC2_H_SYNC_STRT_WID, CRTC2_V_TOTAL_DISP, CRTC2_V_SYNC_STRT_WID, CRTC2_OFFSET,
    CRTC2_OFFSET_CNTL, CRTC2_PITCH,
    GPIO_VGA_DDC, GPIO_DVI_DDC, GPIO_MONID, GPIO_CRT2_DDC, ZV_LCDPAD_A, ZV_LCDPAD_EN, ZV_LCDPAD_MASK,
    CRTC_MORE_CNTL, CRTC_EXT_CNTL, CRTC2_GEN_CNTL, CRTC_GEN_CNTL
};
#define kPictures COUNT(kPicture)

static struct {
    UInt32 pll[P_COUNT], reg[R_COUNT], mc[M_COUNT], picture[kPictures];
    UInt32 lower[8], upper[8], info[8], surface;
    UInt32 clocks[6];                   /* the clock controls as they were, clock gating included */
    Boolean valid;
} gSaved;
static const UInt8 kClocks[6] = { pllSCLK_CNTL2, pllSCLK_CNTL, pllSCLK_MORE_CNTL, pllMCLK_CNTL, pllVCLK_ECP_CNTL, pllPIXCLKS_CNTL };

/* ---- going to sleep ---- */
/* radeon_pm_disable_dynamic_mode, RV350 */
static void AllClocksOn(void)
{
    PLLBits(pllSCLK_CNTL2, 0, SCLK_CNTL2__R300_FORCE_TCL | SCLK_CNTL2__R300_FORCE_GA | SCLK_CNTL2__R300_FORCE_CBA);
    PLLBits(pllSCLK_CNTL, 0, SCLK_CNTL__FORCE_DISP2 | SCLK_CNTL__FORCE_CP | SCLK_CNTL__FORCE_HDP |
        SCLK_CNTL__FORCE_DISP1 | SCLK_CNTL__FORCE_TOP | SCLK_CNTL__FORCE_E2 | SCLK_CNTL__R300_FORCE_VAP |
        SCLK_CNTL__FORCE_IDCT | SCLK_CNTL__FORCE_VIP | SCLK_CNTL__R300_FORCE_SR | SCLK_CNTL__R300_FORCE_PX |
        SCLK_CNTL__R300_FORCE_TX | SCLK_CNTL__R300_FORCE_US | SCLK_CNTL__FORCE_TV_SCLK | SCLK_CNTL__R300_FORCE_SU |
        SCLK_CNTL__FORCE_OV0);
    PLLBits(pllSCLK_MORE_CNTL, 0, SCLK_MORE_CNTL__FORCE_DISPREGS | SCLK_MORE_CNTL__FORCE_MC_GUI | SCLK_MORE_CNTL__FORCE_MC_HOST);
    PLLBits(pllMCLK_CNTL, 0, MCLK_CNTL__FORCE_MCLKA | MCLK_CNTL__FORCE_MCLKB | MCLK_CNTL__FORCE_YCLKA |
        MCLK_CNTL__FORCE_YCLKB | MCLK_CNTL__FORCE_MC);
    PLLBits(pllVCLK_ECP_CNTL, VCLK_ECP_CNTL__PIXCLK_ALWAYS_ONb | VCLK_ECP_CNTL__PIXCLK_DAC_ALWAYS_ONb |
        VCLK_ECP_CNTL__R300_DISP_DAC_PIXCLK_DAC_BLANK_OFF, 0);
    PLLBits(pllPIXCLKS_CNTL, PIXCLKS_CNTL__PIX2CLK_ALWAYS_ONb | PIXCLKS_CNTL__PIX2CLK_DAC_ALWAYS_ONb |
        PIXCLKS_CNTL__DISP_TVOUT_PIXCLK_TV_ALWAYS_ONb | PIXCLKS_CNTL__R300_DVOCLK_ALWAYS_ONb |
        PIXCLKS_CNTL__PIXCLK_BLEND_ALWAYS_ONb | PIXCLKS_CNTL__PIXCLK_GV_ALWAYS_ONb |
        PIXCLKS_CNTL__R300_PIXCLK_DVO_ALWAYS_ONb | PIXCLKS_CNTL__PIXCLK_LVDS_ALWAYS_ONb |
        PIXCLKS_CNTL__PIXCLK_TMDS_ALWAYS_ONb | PIXCLKS_CNTL__R300_PIXCLK_TRANS_ALWAYS_ONb |
        PIXCLKS_CNTL__R300_PIXCLK_TVO_ALWAYS_ONb | PIXCLKS_CNTL__R300_P2G2CLK_ALWAYS_ONb |
        PIXCLKS_CNTL__R300_DISP_DAC_PIXCLK_DAC2_BLANK_OFF, 0);
}

void RadeonSleep(volatile UInt8 *regs)
{
    int i;
    gRegs = regs;
    gSaved.valid = false;
    for (i = 0; i < 6; i++) gSaved.clocks[i] = INPLL(kClocks[i]);
    AllClocksOn();
    Ms(50);
    for (i = 0; i < P_COUNT; i++) gSaved.pll[i] = INPLL(kPLL[i]);
    for (i = 0; i < R_COUNT; i++) gSaved.reg[i] = INREG(kReg[i]);
    for (i = 0; i < M_COUNT; i++) gSaved.mc[i] = INMC(kMC[i]);
    for (i = 0; i < kPictures; i++) gSaved.picture[i] = INREG(kPicture[i]);
    for (i = 0; i < 8; i++) {
        gSaved.lower[i] = INREG(SURFACE0_LOWER_BOUND + 0x10 * i);
        gSaved.upper[i] = INREG(SURFACE0_UPPER_BOUND + 0x10 * i);
        gSaved.info[i] = INREG(SURFACE0_INFO + 0x10 * i);
    }
    gSaved.surface = INREG(SURFACE_CNTL);
    gSaved.valid = true;

    /* the panel off, in its order */
    Ms(2);
    OUTREG(LVDS_GEN_CNTL, INREG(LVDS_GEN_CNTL) & ~(UInt32)(LVDS_BL_MOD_EN | LVDS_BLON));
    Ms(2);
    OUTREG(LVDS_GEN_CNTL, INREG(LVDS_GEN_CNTL) & ~(UInt32)(LVDS_EN | LVDS_ON));
    OUTREG(LVDS_PLL_CNTL, (INREG(LVDS_PLL_CNTL) & ~0x30000UL) | 0x20000);
    Ms(20);
    OUTREG(LVDS_GEN_CNTL, INREG(LVDS_GEN_CNTL) & ~(UInt32)LVDS_DIGON);
}

/* radeon_check_power_loss. The caller has made sure that the registers answer. */
Boolean RadeonLostPower(void)
{
    return gSaved.valid && (gSaved.pll[P_CLK_PIN] != INPLL(CLK_PIN_CNTL) || gSaved.pll[P_MCLK] != INPLL(MCLK_CNTL) ||
                            gSaved.pll[P_SCLK] != INPLL(SCLK_CNTL));
}

/* ---- starting again: radeon_reinitialize_M10 ---- */
static void PadStrength(void)
{
    UInt32 last;
    int i, changes = 0;
    OUTREG(PAD_CTLR_STRENGTH, INREG(PAD_CTLR_STRENGTH) & ~(UInt32)PAD_MANUAL_OVERRIDE);
    last = INREG(PAD_CTLR_STRENGTH);
    for (i = 0; i < 65; i++) {
        UInt32 now;
        Ms(1);
        now = INREG(PAD_CTLR_STRENGTH);
        if (now == last) continue;
        last = now;
        i = 0;
        if (++changes > 10) break;
    }
}

static void MemoryController(void)
{
    static const UInt8 order[] = { M_WR_LAT, M_IMP, M_C0, M_C1, M_D0, M_D1, M_BIST3, M_A0, M_A1, M_B0, M_B1, M_DEBUG,
                                   M_DLL, M_IMP0, M_ELPIDA, M_READ_CD };
    int i;
    OUTREG(MC_CNTL, gSaved.reg[R_MC]);
    OUTREG(MC_INIT_GFX_LAT_TIMER, gSaved.reg[R_GFX_LAT]);
    OUTREG(MC_INIT_MISC_LAT_TIMER, gSaved.reg[R_MISC_LAT]);
    OUTREG(MEM_SDRAM_MODE_REG, gSaved.reg[R_SDRAM_MODE] & ~(UInt32)MEM_SDRAM_MODE_REG__MC_INIT_COMPLETE);
    OUTREG(MC_TIMING_CNTL, gSaved.reg[R_TIMING]);
    OUTREG(MEM_REFRESH_CNTL, gSaved.reg[R_REFRESH]);
    OUTREG(MC_READ_CNTL_AB, gSaved.reg[R_READ_AB]);
    OUTREG(MC_CHIP_IO_OE_CNTL_AB, gSaved.reg[R_OE_AB]);
    OUTREG(MC_IOPAD_CNTL, gSaved.reg[R_IOPAD]);
    OUTREG(MC_DEBUG, gSaved.reg[R_MC_DEBUG]);
    for (i = 0; i < COUNT(order); i++) OUTMC(kMC[order[i]], gSaved.mc[order[i]]);
    OUTREG(MC_IND_INDEX, 0);
}

/* radeon_pm_start_mclk_sclk */
static void StartClocks(void)
{
    UInt32 v;
    PLLBits(pllSCLK_CNTL, SCLK_CNTL__SCLK_SRC_SEL_MASK, 0);         /* from PCI for now */
    v = INPLL(pllSPLL_CNTL);
    OUTREG8(CLOCK_CNTL_INDEX, pllSPLL_CNTL + PLL_WR_EN);
    OUTREG8(CLOCK_CNTL_DATA + 1, (UInt8)(v >> 8));
    PLLBits(pllM_SPLL_REF_FB_DIV, 0x00FF0000, gSaved.pll[P_M_SPLL_DIV] & 0x00FF0000);
    PLLBits(pllSPLL_CNTL, 1, 0);                                    /* power */
    (void)INPLL(pllSPLL_CNTL);
    Ms(10);
    PLLBits(pllSPLL_CNTL, 2, 0);                                    /* out of reset */
    (void)INPLL(pllSPLL_CNTL);
    Ms(10);
    PLLBits(pllSCLK_CNTL, SCLK_CNTL__SCLK_SRC_SEL_MASK, gSaved.pll[P_SCLK] & SCLK_CNTL__SCLK_SRC_SEL_MASK);
    (void)INPLL(pllSCLK_CNTL);
    Ms(10);
    v = INPLL(pllMPLL_CNTL);
    OUTREG8(CLOCK_CNTL_INDEX, pllMPLL_CNTL + PLL_WR_EN);
    OUTREG8(CLOCK_CNTL_DATA + 1, (UInt8)(v >> 8));
    PLLBits(pllM_SPLL_REF_FB_DIV, 0x0000FF00, gSaved.pll[P_M_SPLL_DIV] & 0x0000FF00);
    PLLBits(pllMPLL_CNTL, 2, 0);
    (void)INPLL(pllMPLL_CNTL);
    Ms(10);
    PLLBits(pllMPLL_CNTL, 1, 0);
    (void)INPLL(pllMPLL_CNTL);
    Ms(10);
    PLLBits(pllMCLK_CNTL, 0, gSaved.pll[P_MCLK] & 0xFFFF);
    (void)INPLL(pllMCLK_CNTL);
    Ms(10);
}

/* radeon_pm_enable_dll_m10 */
static void MemoryDLL(void)
{
    UInt32 mc = INREG(MC_CNTL), sleep = 0, reset = 0, v;
    Boolean ab, cd;
    OUTMC(ixR300_MC_DLL_CNTL, gSaved.mc[M_DLL]);
    ab = (mc & 3) == 0 || (mc & 3) == 2 || ((mc & 3) == 1 && !(mc & 4));
    cd = (mc & 3) == 2 || ((mc & 3) == 1 && (mc & 4));
    if (ab) {
        sleep |= MDLL_R300_RDCK__MRDCKA_SLEEP;
        reset |= MDLL_R300_RDCK__MRDCKA_RESET;
        if ((mc & 3) != 0) {
            sleep |= MDLL_R300_RDCK__MRDCKB_SLEEP;
            reset |= MDLL_R300_RDCK__MRDCKB_RESET;
        }
    }
    if (cd) {
        sleep |= MDLL_R300_RDCK__MRDCKC_SLEEP | MDLL_R300_RDCK__MRDCKD_SLEEP;
        reset |= MDLL_R300_RDCK__MRDCKC_RESET | MDLL_R300_RDCK__MRDCKD_RESET;
    }
    v = INPLL(pllMDLL_RDCKA) & ~sleep;
    OUTPLL(pllMDLL_RDCKA, v);
    Ms(1);
    OUTPLL(pllMDLL_RDCKA, v & ~reset);
    Ms(5);
}

/* radeon_pm_yclk_mclk_sync_m10 */
static void MemorySync(void)
{
    UInt32 a = INMC(ixR300_MC_CHP_IO_CNTL_A1) & ~(UInt32)MC_CHP_IO_CNTL_A1__MEM_SYNC_ENA_MASK;
    UInt32 b = INMC(ixR300_MC_CHP_IO_CNTL_B1) & ~(UInt32)MC_CHP_IO_CNTL_B1__MEM_SYNC_ENB_MASK;
    OUTMC(ixR300_MC_CHP_IO_CNTL_A1, a | (1UL << MC_CHP_IO_CNTL_A1__MEM_SYNC_ENA__SHIFT));
    OUTMC(ixR300_MC_CHP_IO_CNTL_B1, b | (1UL << MC_CHP_IO_CNTL_B1__MEM_SYNC_ENB__SHIFT));
    OUTMC(ixR300_MC_CHP_IO_CNTL_A1, a);
    OUTMC(ixR300_MC_CHP_IO_CNTL_B1, b);
    Ms(1);
}

/* radeon_pm_full_reset_sdram, RV350. The table is the card's own property ATY,MRT. */
static void Memory(const UInt32 *table, int count)
{
    UInt32 crtc = INREG(CRTC_GEN_CNTL), crtc2 = INREG(CRTC2_GEN_CNTL), more = INREG(CRTC_MORE_CNTL);
    UInt32 fp = INREG(FP_GEN_CNTL), fp2 = INREG(FP2_GEN_CNTL), refresh, v;
    int i, n;
    OUTREG(CRTC_MORE_CNTL, 0);
    OUTREG(FP_GEN_CNTL, 0);
    OUTREG(FP2_GEN_CNTL, 0);
    OUTREG(CRTC_GEN_CNTL, crtc | CRTC_GEN_CNTL__CRTC_DISP_REQ_EN_B);
    OUTREG(CRTC2_GEN_CNTL, crtc2 | CRTC2_GEN_CNTL__CRTC2_DISP_REQ_EN_B);
    Ms(30);
    refresh = INREG(MEM_REFRESH_CNTL) & ~(UInt32)MEM_REFRESH_CNTL__MEM_REFRESH_DIS;
    OUTREG(MEM_REFRESH_CNTL, refresh | MEM_REFRESH_CNTL__MEM_REFRESH_DIS);
    MemoryDLL();
    MemorySync();
    v = table[0];
    OUTREG(MEM_SDRAM_MODE_REG, v);
    for (i = 0; i < count; i++) {
        if (table[i] == 0xFFFFFFFF) {
            for (n = 0; n < 100; n++) {
                Ms(1);
                if (INREG(MC_STATUS) & (MC_STATUS__MEM_PWRUP_COMPL_A | MC_STATUS__MEM_PWRUP_COMPL_B)) break;
            }
        } else {
            v &= ~(UInt32)(MEM_SDRAM_MODE_REG__MEM_MODE_REG_MASK | MEM_SDRAM_MODE_REG__MC_INIT_COMPLETE |
                           MEM_SDRAM_MODE_REG__MEM_SDRAM_RESET);
            v |= table[i];
            OUTREG(MEM_SDRAM_MODE_REG, v);
            Ms(1);
        }
    }
    OUTREG(MEM_REFRESH_CNTL, refresh);
    Ms(30);
    OUTREG(CRTC_GEN_CNTL, crtc);
    OUTREG(CRTC2_GEN_CNTL, crtc2);
    OUTREG(FP_GEN_CNTL, fp);
    OUTREG(FP2_GEN_CNTL, fp2);
    OUTREG(CRTC_MORE_CNTL, more);
    Ms(15);
}

/* radeon_pm_m10_disable_spread_spectrum, radeon_pm_restore_pixel_pll */
static void PixelClock(void)
{
    UInt32 v;
    Ms(20);
    v = INREG(VGA_DDA_ON_OFF);
    OUTREG(VGA_DDA_ON_OFF, v);
    Ms(1);
    OUTPLL(pllSSPLL_CNTL, 0xBF03);
    OUTPLL(pllSS_INT_CNTL, gSaved.pll[P_SS_INT] & ~3UL);
    OUTREG(VGA_DDA_ON_OFF, v | 0x3F0);
    Ms(1);

    OUTREG8(CLOCK_CNTL_INDEX, pllHTOTAL_CNTL + PLL_WR_EN);
    OUTREG8(CLOCK_CNTL_DATA, 0);
    PLLBits(pllVCLK_ECP_CNTL, 0, 0x80);
    Ms(5);
    PLLBits(pllPPLL_REF_DIV, PPLL_REF_DIV_MASK, gSaved.pll[P_PPLL_REF] & PPLL_REF_DIV_MASK);
    (void)INPLL(pllPPLL_REF_DIV);
    v = INPLL(pllPPLL_CNTL);
    OUTREG8(CLOCK_CNTL_INDEX, pllSPLL_CNTL + PLL_WR_EN);
    OUTREG8(CLOCK_CNTL_DATA + 1, (UInt8)(v >> 8));
    OUTPLL(pllPPLL_DIV_0, gSaved.pll[P_PPLL_DIV0]);
    PLLBits(pllPPLL_CNTL, 2, 0);
    Ms(5);
    PLLBits(pllPPLL_CNTL, 1, 0);
    Ms(5);
    PLLBits(pllVCLK_ECP_CNTL, 0, 3);
    Ms(5);
    PLLBits(pllVCLK_ECP_CNTL, 0, 3);
    Ms(5);
    OUTREG8(CLOCK_CNTL_INDEX + 1, 0);
}

/* radeon_pm_m10_enable_lvds_spread_spectrum */
static void PanelClock(void)
{
    UInt32 v = INREG(VGA_DDA_ON_OFF);
    OUTREG(VGA_DDA_ON_OFF, v);
    Ms(1);
    OUTPLL(pllSSPLL_CNTL, gSaved.pll[P_SSPLL] | 3);
    Ms(3);
    OUTPLL(pllSSPLL_REF_DIV, gSaved.pll[P_SSPLL_REF]);
    OUTPLL(pllSSPLL_DIV_0, gSaved.pll[P_SSPLL_DIV]);
    PLLBits(pllSSPLL_CNTL, 2, 0);
    Ms(6);
    PLLBits(pllSSPLL_CNTL, 1, 0);
    Ms(5);
    OUTPLL(pllSS_INT_CNTL, gSaved.pll[P_SS_INT]);
    OUTREG(VGA_DDA_ON_OFF, v | 8);
    Ms(20);
    OUTREG(LVDS_GEN_CNTL, INREG(LVDS_GEN_CNTL) | LVDS_EN);
    OUTREG(LVDS_PLL_CNTL, (INREG(LVDS_PLL_CNTL) & ~0x30000UL) | 0x10000);
    OUTPLL(pllSCLK_MORE_CNTL, gSaved.pll[P_SCLK_MORE]);
    OUTPLL(pllSS_TST_CNTL, gSaved.pll[P_SS_TST]);
    (void)INREG(RBBM_STATUS);
    PLLBits(pllSS_TST_CNTL, 0, 0x00400000);
}

/* Not in Linux: for a chip that still runs (the test). After a loss of power its clocks come from the PCI bus; a running
 * one must be put there before its PLLs stop, or its registers stop answering and the Mac hangs. */
static void ClocksFromPCI(void)
{
    OUTREG(CRTC_GEN_CNTL, INREG(CRTC_GEN_CNTL) | CRTC_GEN_CNTL__CRTC_DISP_REQ_EN_B);
    OUTREG(CRTC2_GEN_CNTL, INREG(CRTC2_GEN_CNTL) | CRTC2_GEN_CNTL__CRTC2_DISP_REQ_EN_B);
    Ms(30);
    PLLBits(pllVCLK_ECP_CNTL, 3, 0);
    PLLBits(pllPIXCLKS_CNTL, 3, 0);
    OUTREG(MEM_REFRESH_CNTL, INREG(MEM_REFRESH_CNTL) | MEM_REFRESH_CNTL__MEM_REFRESH_DIS);
    Ms(1);
    PLLBits(pllMCLK_CNTL, 0xFFFF, 0);
    (void)INPLL(pllMCLK_CNTL);
    Ms(10);
    PLLBits(pllSCLK_CNTL, SCLK_CNTL__SCLK_SRC_SEL_MASK, 0);
    (void)INPLL(pllSCLK_CNTL);
    Ms(10);
}

static void Restart(volatile UInt8 *memory, const UInt32 *table, int count)
{
    int i;
    OUTREG(MC_AGP_LOCATION, gSaved.reg[R_AGP_LOC]);
    OUTREG(DISPLAY_BASE_ADDR, gSaved.reg[R_BASE]);
    OUTREG(CRTC2_DISPLAY_BASE_ADDR, gSaved.reg[R_BASE2]);
    OUTREG(MC_FB_LOCATION, gSaved.reg[R_FB_LOC]);
    OUTREG(OV0_BASE_ADDR, gSaved.reg[R_OV0_BASE]);
    OUTREG(CNFG_MEMSIZE, gSaved.reg[R_MEMSIZE]);
    OUTREG(BUS_CNTL, gSaved.reg[R_BUS]);
    OUTREG(BUS_CNTL1, gSaved.reg[R_BUS1]);
    OUTREG(MPP_TB_CONFIG, gSaved.reg[R_MPP_TB]);
    OUTREG(FCP_CNTL, gSaved.reg[R_FCP]);
    OUTREG(RBBM_CNTL, gSaved.reg[R_RBBM]);
    OUTREG(DAC_CNTL, gSaved.reg[R_DAC]);
    OUTREG(DAC_MACRO_CNTL, (INREG(DAC_MACRO_CNTL) & ~6UL) | 8);
    OUTREG(DAC_MACRO_CNTL, (INREG(DAC_MACRO_CNTL) & ~6UL) | 8);
    OUTREG(DAC_CNTL2, INREG(DAC_CNTL2) | DAC2_EXPAND_MODE);
    PadStrength();

    PLLBits(pllPPLL_CNTL, 0, 3);                        /* every PLL off and in reset */
    PLLBits(pllP2PLL_CNTL, 0, 3);
    PLLBits(pllSPLL_CNTL, 0, 3);
    PLLBits(pllMPLL_CNTL, 0, 3);
    (void)INREG(SURFACE_CNTL);
    OUTREG(SURFACE_CNTL, 0);
    OUTREG(TV_DAC_CNTL, (INREG(TV_DAC_CNTL) & ~(UInt32)TV_DAC_CNTL_BGADJ_MASK) | (8UL << TV_DAC_CNTL_BGADJ__SHIFT));
    OUTREG(TV_DAC_CNTL, (INREG(TV_DAC_CNTL) & ~(UInt32)TV_DAC_CNTL_DACADJ_MASK) | (7UL << TV_DAC_CNTL_DACADJ__SHIFT));

    OUTREG(AGP_CNTL, gSaved.reg[R_AGP]);
    OUTREG(HOST_PATH_CNTL, gSaved.reg[R_HOST_PATH]);
    OUTREG(DISP_MISC_CNTL, gSaved.reg[R_DISP_MISC]);
    OUTPLL(pllCLK_PWRMGT_CNTL, gSaved.pll[P_CLK_PWRMGT] & ~(UInt32)(CLK_PWRMGT_CNTL__ACTIVE_HILO_LAT_MASK | CLK_PWRMGT_CNTL__MC_BUSY));
    OUTREG(PAD_CTLR_MISC, gSaved.reg[R_PAD_MISC]);
    OUTREG(FW_CNTL, gSaved.reg[R_FW]);
    OUTREG(HDP_DEBUG, gSaved.reg[R_HDP_DEBUG]);
    OUTREG(PAMAC0_DLY_CNTL, gSaved.reg[R_PAMAC0]);
    OUTREG(PAMAC1_DLY_CNTL, gSaved.reg[R_PAMAC1]);
    OUTREG(PAMAC2_DLY_CNTL, gSaved.reg[R_PAMAC2]);
    MemoryController();

    OUTREG(CRTC_GEN_CNTL, INREG(CRTC_GEN_CNTL) | CRTC_GEN_CNTL__CRTC_DISP_REQ_EN_B);
    OUTREG(CRTC2_GEN_CNTL, INREG(CRTC2_GEN_CNTL) | CRTC2_GEN_CNTL__CRTC2_DISP_REQ_EN_B);
    Ms(30);
    OUTREG(MEM_REFRESH_CNTL, INREG(MEM_REFRESH_CNTL) | MEM_REFRESH_CNTL__MEM_REFRESH_DIS);
    OUTPLL(pllCLK_PIN_CNTL, gSaved.pll[P_CLK_PIN]);
    OUTPLL(pllMCLK_CNTL, (gSaved.pll[P_MCLK] & 0xFF000000) | MCLK_CNTL__FORCE_MCLKA | MCLK_CNTL__FORCE_MCLKB |
           MCLK_CNTL__FORCE_YCLKA | MCLK_CNTL__FORCE_YCLKB | MCLK_CNTL__FORCE_MC);
    PLLBits(pllSCLK_CNTL, 0, SCLK_CNTL__FORCE_DISP2 | SCLK_CNTL__FORCE_CP | SCLK_CNTL__FORCE_HDP |
        SCLK_CNTL__FORCE_DISP1 | SCLK_CNTL__FORCE_TOP | SCLK_CNTL__FORCE_E2 | SCLK_CNTL__FORCE_SE |
        SCLK_CNTL__FORCE_IDCT | SCLK_CNTL__FORCE_VIP | SCLK_CNTL__FORCE_PB | SCLK_CNTL__FORCE_TAM |
        SCLK_CNTL__FORCE_TDM | SCLK_CNTL__FORCE_RB | SCLK_CNTL__FORCE_TV_SCLK | SCLK_CNTL__FORCE_SUBPIC |
        SCLK_CNTL__FORCE_OV0 | SCLK_CNTL__CP_MAX_DYN_STOP_LAT | SCLK_CNTL__HDP_MAX_DYN_STOP_LAT |
        SCLK_CNTL__TV_MAX_DYN_STOP_LAT | SCLK_CNTL__E2_MAX_DYN_STOP_LAT | SCLK_CNTL__SE_MAX_DYN_STOP_LAT |
        SCLK_CNTL__IDCT_MAX_DYN_STOP_LAT | SCLK_CNTL__VIP_MAX_DYN_STOP_LAT | SCLK_CNTL__RE_MAX_DYN_STOP_LAT |
        SCLK_CNTL__PB_MAX_DYN_STOP_LAT | SCLK_CNTL__TAM_MAX_DYN_STOP_LAT | SCLK_CNTL__TDM_MAX_DYN_STOP_LAT |
        SCLK_CNTL__RB_MAX_DYN_STOP_LAT);
    OUTPLL(pllVCLK_ECP_CNTL, 0);
    OUTPLL(pllPIXCLKS_CNTL, 0);
    OUTPLL(pllMCLK_MISC, MCLK_MISC__MC_MCLK_MAX_DYN_STOP_LAT | MCLK_MISC__IO_MCLK_MAX_DYN_STOP_LAT);
    Ms(5);
    OUTPLL(pllM_SPLL_REF_FB_DIV, gSaved.pll[P_M_SPLL_DIV]);
    OUTPLL(pllMPLL_AUX_CNTL, gSaved.pll[P_MPLL_AUX]);
    OUTPLL(pllSPLL_AUX_CNTL, gSaved.pll[P_SPLL_AUX]);
    OUTPLL(pllPPLL_CNTL, gSaved.pll[P_PPLL] | 3);
    OUTPLL(pllP2PLL_CNTL, gSaved.pll[P_P2PLL] | 3);
    OUTPLL(pllMPLL_CNTL, gSaved.pll[P_MPLL] | 3);
    OUTPLL(pllSPLL_CNTL, gSaved.pll[P_SPLL] | 3);
    OUTMC(ixR300_MC_DLL_CNTL, gSaved.mc[M_DLL]);
    OUTPLL(pllMDLL_RDCKA, gSaved.pll[P_MDLL_RDCKA] | 0xFF);
    Ms(5);
    OUTPLL(pllPLL_PWRMGT_CNTL, gSaved.pll[P_PLL_PWRMGT]);
    OUTPLL(pllHTOTAL_CNTL, 0);
    OUTPLL(pllHTOTAL2_CNTL, 0);
    PLLBits(pllSCLK_CNTL2, 0, 0);
    PLLBits(pllSCLK_MORE_CNTL, 0, SCLK_MORE_CNTL__FORCE_DISPREGS | SCLK_MORE_CNTL__FORCE_MC_GUI | SCLK_MORE_CNTL__FORCE_MC_HOST);
    StartClocks();
    Memory(table, count);

    OUTREG(DAC_CNTL2, INREG(DAC_CNTL2) | 0x20);         /* both palettes to gray */
    for (i = 0; i < 256; i++) OUTREG(PALETTE_30_DATA, 0x15555555);
    OUTREG(DAC_CNTL2, INREG(DAC_CNTL2) & ~0x20UL);
    Ms(1);
    for (i = 0; i < 256; i++) OUTREG(PALETTE_30_DATA, 0x15555555);
    Ms(3);
    OUTREG(FP_GEN_CNTL, gSaved.reg[R_FP_GEN]);
    OUTREG(FP2_GEN_CNTL, gSaved.reg[R_FP2_GEN]);
    OUTREG(LVDS_GEN_CNTL, gSaved.reg[R_LVDS_GEN] & ~(UInt32)(LVDS_EN | LVDS_ON | LVDS_DIGON | LVDS_BLON | LVDS_BL_MOD_EN));
    OUTREG(LVDS_PLL_CNTL, (gSaved.reg[R_LVDS_PLL] & ~0xF0000UL) | 0x20000);
    OUTREG(DISP_OUTPUT_CNTL, gSaved.reg[R_DISP_OUTPUT]);
    OUTREG(GPIOPAD_A, gSaved.reg[R_GPIOPAD_A]);
    OUTREG(GPIOPAD_EN, gSaved.reg[R_GPIOPAD_EN]);
    OUTREG(GPIOPAD_MASK, gSaved.reg[R_GPIOPAD_MASK]);
    for (i = 0; i < 0x8000; i++) memory[i] = 0;
    __asm__ volatile("eieio" : : : "memory");
    Ms(40);
    OUTREG(LVDS_GEN_CNTL, INREG(LVDS_GEN_CNTL) | LVDS_DIGON | LVDS_ON);
    Ms(40);
    OUTREG(GRPH_BUFFER_CNTL, gSaved.reg[R_GRPH]);
    OUTREG(GRPH2_BUFFER_CNTL, gSaved.reg[R_GRPH2]);
    PixelClock();
    PanelClock();
}

/* The picture's own clock, as radeon_write_pll_regs sets it, with the dividers that were in use. */
static void PictureClock(void)
{
    UInt32 atomic = PPLL_ATOMIC_UPDATE_EN | PPLL_VGA_ATOMIC_UPDATE_EN;
    int i;
    PLLBits(VCLK_ECP_CNTL, VCLK_SRC_SEL_MASK, VCLK_SRC_SEL_CPUCLK);
    PLLBits(PPLL_CNTL, 0, PPLL_RESET | atomic);
    OUTREG8(CLOCK_CNTL_INDEX + 1, (UInt8)((gSaved.reg[R_CLOCK_INDEX] & PPLL_DIV_SEL_MASK) >> 8));
    OUTPLL(PPLL_REF_DIV, gSaved.pll[P_PPLL_REF] & ~(UInt32)PPLL_ATOMIC_UPDATE_W);
    OUTPLL(pllPPLL_DIV_0, gSaved.pll[P_PPLL_DIV0]);
    OUTPLL(pllPPLL_DIV_1, gSaved.pll[P_PPLL_DIV1]);
    OUTPLL(pllPPLL_DIV_2, gSaved.pll[P_PPLL_DIV2]);
    OUTPLL(pllPPLL_DIV_3, gSaved.pll[P_PPLL_DIV3]);
    for (i = 0; i < 10000 && (INPLL(PPLL_REF_DIV) & PPLL_ATOMIC_UPDATE_R); i++) {}
    PLLBits(PPLL_REF_DIV, 0, PPLL_ATOMIC_UPDATE_W);
    for (i = 0; i < 10000 && (INPLL(PPLL_REF_DIV) & PPLL_ATOMIC_UPDATE_R); i++) {}
    OUTPLL(HTOTAL_CNTL, gSaved.pll[P_HTOTAL]);
    PLLBits(PPLL_CNTL, PPLL_RESET | PPLL_SLEEP | atomic, 0);
    Ms(5);
    OUTPLL(VCLK_ECP_CNTL, gSaved.pll[P_VCLK_ECP]);
}

/* The second output, only if it was running. */
static void SecondClock(void)
{
    OUTPLL(pllP2PLL_REF_DIV, gSaved.pll[P_P2PLL_REF]);
    OUTPLL(pllP2PLL_DIV_0, gSaved.pll[P_P2PLL_DIV0]);
    OUTPLL(pllHTOTAL2_CNTL, gSaved.pll[P_HTOTAL2]);
    OUTPLL(P2PLL_CNTL, gSaved.pll[P_P2PLL]);
    Ms(5);
}

Boolean RadeonWake(volatile UInt8 *memory, const UInt32 *table, int count, Boolean lost)
{
    UInt32 light = LVDS_BLON | LVDS_BL_MOD_EN;
    int i;
    if (!gSaved.valid || !gRegs) return false;
    if (lost) {
        if (!table || count < 2) return false;
        if (!RadeonLostPower()) ClocksFromPCI();
        Restart(memory, table, count);
        for (i = 0; i < 8; i++) {
            OUTREG(SURFACE0_LOWER_BOUND + 0x10 * i, gSaved.lower[i]);
            OUTREG(SURFACE0_UPPER_BOUND + 0x10 * i, gSaved.upper[i]);
            OUTREG(SURFACE0_INFO + 0x10 * i, gSaved.info[i]);
        }
        OUTREG(SURFACE_CNTL, gSaved.surface);
        PictureClock();
        SecondClock();
        OUTPLL(pllPIXCLKS_CNTL, gSaved.pll[P_PIXCLKS]);
        OUTREG(DAC_MACRO_CNTL, gSaved.reg[R_DAC_MACRO]);
        OUTREG(TV_DAC_CNTL, gSaved.reg[R_TV_DAC]);
        OUTREG(DAC_CNTL2, gSaved.reg[R_DAC2]);
        for (i = 0; i < kPictures; i++) OUTREG(kPicture[i], gSaved.picture[i]);
        OUTPLL(pllMCLK_MISC, gSaved.pll[P_MCLK_MISC]);
        OUTPLL(pllCLK_PWRMGT_CNTL, gSaved.pll[P_CLK_PWRMGT]);
        OUTPLL(pllSS_TST_CNTL, gSaved.pll[P_SS_TST]);
    }
    /* the panel: power, then its data, then (the caller, once the picture is back) its light */
    OUTREG(LVDS_GEN_CNTL, (INREG(LVDS_GEN_CNTL) & ~light) | LVDS_DIGON);
    Ms(20);
    OUTREG(LVDS_PLL_CNTL, gSaved.reg[R_LVDS_PLL]);
    Ms(2);
    OUTREG(LVDS_GEN_CNTL, gSaved.reg[R_LVDS_GEN] & ~light);
    Ms(20);
    for (i = 0; i < 6; i++) OUTPLL(kClocks[i], gSaved.clocks[i]);
    return true;
}

void RadeonLight(void) { OUTREG(LVDS_GEN_CNTL, gSaved.reg[R_LVDS_GEN]); }

/* For the test: how many saved registers do not hold their value now, and the first few of them.
 * The kind is in the high half: 1 clock, 2 register, 3 memory controller, 4 picture. */
int RadeonCompare(RadeonDifference *to, int room)
{
    int i, n = 0;
#define LOOK(kind, at, before, after) do { UInt32 b_ = (before), a_ = (after); if (a_ != b_) { if (n < room) { \
        to[n].where = ((UInt32)(kind) << 16) | (at); to[n].was = b_; to[n].now = a_; } n++; } } while (0)
    if (!gSaved.valid) return -1;
    for (i = 0; i < P_COUNT; i++) {
        UInt32 was = gSaved.pll[i];
        int k;
        for (k = 0; k < 6; k++) if (kClocks[k] == kPLL[i]) was = gSaved.clocks[k];
        LOOK(1, kPLL[i], was, INPLL(kPLL[i]));
    }
    for (i = 0; i < R_COUNT; i++) if (kReg[i] != CLOCK_CNTL_INDEX) LOOK(2, kReg[i], gSaved.reg[i], INREG(kReg[i]));
    for (i = 0; i < M_COUNT; i++) LOOK(3, kMC[i], gSaved.mc[i], INMC(kMC[i]));
    for (i = 0; i < kPictures; i++) LOOK(4, kPicture[i], gSaved.picture[i], INREG(kPicture[i]));
#undef LOOK
    return n;
}
