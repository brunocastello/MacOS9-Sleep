# Sleep on the iBook G4 (PowerBook6,7), Mac OS 9.2.2: findings, 2026-12-26

Static analysis, except where a hardware result is given.

**Hardware, test 1 (2026-12-26): with the patched plugin the iBook boots normally.** The user also
confirmed the alert text of item 1 (seen earlier, without the plugin). Sleep and dimming not tested yet.

1. No CPU plugin registered -> via-pmu-99 calls `PMBridgeAcknowledge(1)` (0x1374) -> NativePowerMgrLib
   refuses sleep AND resets the dim timer (`CheckDimTimer` 0x88dc). Alert: STR# -20981 item 16 (confirmed by the user).
2. The plugin is `Extensions:Multiprocessing:Apple CPU Plugins` 4.0.1, `cpup` 4 (Core99Plugin).
3. Likely boot hang: NativePowerMgrLib (0x15d0, 0x5978) calls selector 12 sub 7 (CPU temperature);
   the plugin polls THRM1 with no timeout (0x63f0-0x63fc). The 7447A has no such sensor. The Mac mini
   community ROM blocks this call in its NanoKernel; the iBook's ROM (sha256 135ec17e...) does not.
4. `tools/patch_cpu_plugins.py` removes that loop. Test 1 = boot only.
5. Before any real sleep: port the fixes of github.com/sethkush/mini-9 `sleepfix.c` (Intrepid FCR bits in
   via-pmu-99, usb@1a clock, NEC OHCI, FCR5), and handle the Radeon (Linux powers it off and
   reinitialises it on this family).
   Sleep Assistant's author says not to use it on an iBook G4.
6. Plan B, screen only: free `CheckDimTimer`/`CheckForUnDim` in the ROM and keep sleep refused. Do not
   just NOP 0x1374: that would also allow a sleep with no CPU support.

Gestalt on the iBook (LightTest): `cput` 0x111, `powr` 0x1F. Unknown: whether PMFeatures bit 0x20 (speed change, writes the `cpu-vcore-select` GPIO) is set.

`core99-plugin.md` and `rom-power-manager.md` are raw analysis notes. The first misses the temperature
loop and says no unbounded poll exists: item 3 above corrects it.

## Screen light (2026-12-26, from the device tree and backlight-2.1.1 in the ROM)

- The iBook's `backlight` node says `backlight-control` = "mnca". For that value the OS 9 driver looks for a
  display node whose name starts with "NVDA" (0x11e8; "ati" would look for "ATY"). The iBook's is
  `ATY,Snowy_A`, so it is never found and OS 9 cannot control the light, even with the CPU plugin in place.
- It then uses private csCode 192 of that display driver: Status = probe (noErr means supported); Control =
  {UInt32 state (7 on, 0 off), UInt32 level 0-255, UInt32 (unknown, data+0xf68)}. Our ndrv answers neither.
- Fix, two parts, both in the ROM file: the one string "NVDA" (backlight-2.1.1.pef file offset 0x32c7)
  -> "ATY,"; and csCode 192 in MacOS9-Video `driver/snowy.c`, writing the light bits of LVDS_GEN_CNTL (0x02D0),
  as Linux's radeon_backlight.c does for "mnca". `lighttest/` checks the register first.

Device tree facts: Open Firmware itself reports cpu-version 80010201 (a 7455; the real PVR in cpu-info is
80030102), so cput 0x111 is likely. mac-io device-id 0x3e (Intrepid), usb@1a clock-id usb2u248 and NEC USB with
sleep-power-state D3cold: the same parts the mini-9 fixes target. power-mgt is via-pmu-99 with its own prim-info.

**Hardware, LightTest (2026-12-26): passed.** LVDS_GEN_CNTL 000DFFA1 before; half light, light off and restore all
seen on the panel. ROM test 1 (light control in the ndrv, "ATY," in the backlight driver) boots on the iBook, and
F1/F2 change the light (user test, 2026-12-26, Multiprocessing folder out). Next: display sleep with the patched plugin.
Function keys (user test, 2026-12-26): F3-F5 (volume) and F7 work, F6 presumed; F1/F2 (brightness) needed the light ROM. See function-keys.md.

## Display sleep (2026-12-26)

**Hardware: with the light ROM and the display timeout at 1 minute, the display did not sleep** (user test).
Likely cause, from the code: `DoDim` -> `DPMSDisplayControl` (0x11d70) -> Display Manager selector 0x3a, with a
16-byte power record (state 1 or 2 asleep, 3 on), for each display. Our snowy ndrv answered controlErr to both
cscSetSync and cscSetPowerState. It now turns the light off for either and restores the level.
Not excluded: the timer never expires (`CheckDimTimer` 0x8898). `dimcheck/` reads its state: globals at *(0xD18);
0x188 last display activity, 0x190 timeout (units of 900 ticks), 0x538 "software still running", 0x194 dimming
disabled, 0x129 bit 2 asleep.

**Hardware, DimCheck (2026-12-26):** the ROM with the new ndrv boots, F1/F2 still work.
- The driver part works: cscSetSync off/on returned noErr, LVDS_GEN_CNTL 000DFFA1 -> 0004FFA1 -> 000DFFA1.
- The timer part works: timeout 4 (60 s); the display's idle time passed it at 0xE10 ticks and kept growing.
- Dimming is held back: 0x538 was 1 during the whole run, so (item 1) no CPU plugin was registered. The user confirms
  the Multiprocessing folder was installed. Booting normally (test 1) never proved that the plugin registers.
- MPLibrary (`ncod` 2, 0x45c) loads every file of type 'cpup' and creator 'MACS' in the folder FindFolder gives for
  'mpxf', and their 'cpup' resources. Our patched file has the right type, creator and code.
- Core99Plugin compares only the first string of `compatible`; uni-n "uni-north", interrupt-controller
  "chrp,open-pic" and mac-io "Keylargo" all match the device tree. `plugincheck/` reads all of this on the iBook.
- The driver's request count read back as 0 because DimCheck used Status(), which passes no address in (fixed; that
  run wrote the record to a stray address, harmless after a restart).

**Hardware, PluginCheck (2026-12-26):** the installed plugin is the patched one and it IS registered (`MPCpuPlugin(0)`
= 1, cput 0x111), yet the Power Manager still holds sleep and dimming back (0x538 = 1). In the code only via-pmu-99's
`P99SecondaryInit` takes that hold, when it finds no plugin; no other caller found in the installed system (compressed
resources not covered). In `boot` 3 the plugins seem to load (0x410) before that step (0xa86), so why it is taken is
open. `holdtest/` reads via-pmu-99's own note (data+0x648) and lets go of the hold for two minutes.

**Hardware, HoldTest (2026-12-26): display sleep works once the hold is let go.** Light off at the 60 s timeout
(000D99A1 -> 000499A1, asleep bit set), back at the first activity with the same level; hold taken again. via-pmu-99's
own note says it saw the plugin (data+0x648 = 1; `P99SetProcessorSpeed` also sets it later), so who takes the hold is
still open. It must be known before real sleep, not for display sleep.

Fix for the display alone: `tools/patch_dimming.py` makes `CheckDimTimer` and `CheckForUnDim` ignore the hold; sleep,
doze and the alert still obey it. It needs no CPU plugin. **Hardware (2026-12-27): sleep-rom-test-2 passed**, the
display sleeps and comes back.

**Open: the light and a loss of power (user report, 2026-12-27).** When the mains failed and the iBook went on battery
the light went out or almost out, F1/F2 did not help, and a restart brought it back. The ROM's light driver reacts to
the power source (callback 0x2380), but its mains and battery tables are identical for this panel (data 0x6b0, 0x6d0),
so that alone does not explain it. Suspects: the light driver left in a state other than 7, or the PMU or the old
battery itself. `lightlog/` records registers, driver state (Status 0x5301 step, 0x530a state, 0x530b level) and battery.

**Hardware, LightLog (2026-12-27, Multiprocessing folder out):** unplugging the adapter did not change the light, and
F1/F2 worked on battery (LVDS_GEN_CNTL, the light driver's level and the driver's record agree throughout). Battery
0xFA-0xFB of 0xFF (98%). The light lost during the mains failure was not reproduced; cause unknown. Any request of
the light driver switches the light bits on, so dead keys then point away from that register. If it happens again: run
LightLog before restarting.

**The hold has a second owner.** With the folder out the count at 0x538 is 2; with the plugin registered it is 1. So
via-pmu-99 takes one only when there is no plugin (as the code says), and something else always takes another. That
unknown owner is what still refuses sleep with the plugin in: find it before real sleep.

Display sleep reaches the ndrv as cscSetSync 7/7 then cscSetPowerState 2; waking as cscSetPowerState 3 then
cscSetSync 0/7.

## Next: real sleep

1. Second owner of the hold: in the code, the ROM's generic screen driver `.Display_Video_Apple_COFB` (parcel
   `Non-existent hardware-0.0d0`, prop `cofb`). Its open takes the hold (0x1404 -> 0x5b28) and only its close gives it
   back (0x1ab4 -> 0x5b58); a failed open does not (0x19bc). It serves any display node without a driver of its own,
   and our ndrv takes only `ATY,Snowy_A`, so it is probably on `ATY,Snowy_B`, the second output. `holdowner/` checks
   that (read only). Fix once confirmed: keep that driver from taking the hold. Do not ship the fix before 2 and 3: with
   the plugin in, the count would reach 0 and real sleep would be allowed.
   User's requirement (2026-12-27): the second output must stay. OS 9 shows it as a phantom display even with nothing
   connected; it was left alone in MacOS9-Video on purpose, for use with an external monitor later. So do not remove or
   block the `ATY,Snowy_B` node or its driver: patch only the two hold calls (0x5b28 and 0x5b58, always both, since a
   lone release would take away via-pmu-99's hold). Real support for that output belongs in our ndrv, which must then
   also bring it back after sleep.
2. Port mini-9 `sleepfix.c`: Intrepid FCR bits in via-pmu-99, usb@1a clock, NEC OHCI, FCR5.
3. Radeon: save and reinitialise in our ndrv (Linux radeon_pm.c, this family is powered off in sleep).
4. Only then a first sleep test, with the plugin in. Until then: lid open, no Sleep.
