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
