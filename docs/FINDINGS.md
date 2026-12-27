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

**Hardware, HoldOwner (2026-12-27, Multiprocessing folder out): second owner confirmed.** Hold 2;
`.Display_Video_Apple_COFB` is open once on `ATY,Snowy_B`, our `.Display_Snowy` on `ATY,Snowy_A`. Only that driver and the
via-pmu drivers import `PMBridgeAcknowledge`. With the plugin in, it alone keeps the count at 1.

User's requirement (2026-12-27): the second output must stay (OS 9 shows it as a phantom display; an external monitor
will be used later). So only the generic driver's two hold calls are patched, never the node or the driver. Real support
for that output, and hiding it when nothing is connected, belong in MacOS9-Video later.

## Next: real sleep

1. Done, NOT on hardware: `tools/patch_sleep.py` (checked by disassembly; changes only the listed words).
   - Generic screen driver: no longer takes or frees the hold.
   - via-pmu-99: Intrepid's bits when the I/O chip goes off. All 16 words of mini-9's fix match this ROM.
   - via-pmu-99: FCR5 saved in MBCR's place, put back right after the CPU wakes and again with the other FCRs.
   **Do not ship it before 2 and 3**: with the plugin in, the hold would be 0 and closing the lid would really sleep.
2. USB: usb@1a's clock gate and the NEC controllers' lost PCI configuration (mini-9 `FixUsb`, `UsbKeepHandler`; run time,
   from the Power Manager's device list at globals+0x308). Apple's OHCI driver is ndrv -20776 `pciclass,0c0310`.
3. Radeon: our ndrv needs a power handler that saves the registers and starts the chip again. Linux
   `radeon_reinitialize_M10` is the reference for this family. That file is GPL-2.0 and MacOS9-Video is MIT: keep any code
   derived from it in its own GPL file, and decide with the user before anything is merged into the public repo.
   **WakeTest on the iBook, 2026-12-27 (commit 1f33f67): PASS for the Radeon.** The chip started again from nothing and
   the picture came back; what differs afterwards (CLK_PIN_CNTL bit 16, MDLL_RDCKA B/C/D off as in Linux, the second
   CRTC's bit 30) looks like status bits. USB: one controller with a clock that stops, two NEC, as expected.
   It also showed `AddDevicePowerHandler` = -13006: something in the system (not identified) already has a "display"
   handler for both outputs, so ours would never have run. Commit 0bc5011 stands in front of those handlers.
   **ROM for the first real sleep (0bc5011 + patch_sleep.py) delivered in sleep-real-1, no result yet**; .bin sha256
   6c135eeb.... WakeTest first (plugin out) must say READY, then the plugin goes in.
   **FIRST REAL SLEEP, 2026-12-27 (0bc5011 + patch_sleep.py + plugin): it slept and woke.** Picture, clicks, keyboard and
   clock came back (window contents and icons a little after the desktop). The cursor did not move, so the Mac had to be
   restarted. Suspected, not confirmed: the driver's frame timer, which moves the cursor, set itself again at each tick
   and stopped for good if one was lost. 3ac65dd starts it again at wake and when a Control call finds it stopped.
   WakeTest before it: our handler stands in front of the system's two (both one routine, in RAM).
   Delivered in sleep-real-2: that ROM and SleepLog, which stays open over the sleep and samples timer and cursor.
   **Sleep Log, 2026-12-27: the frame timer was not the cause.** It ran before and after; the mouse position in low memory
   did not change in 20 samples. The Radeon and both NEC controllers lost their power and were set up again: a real sleep.
   Likely cause: the user's own Trackpad Driver (MacOS9-Trackpad) keeps the sensors' resting level from startup; the pad
   measures it again after a sleep, which reads as several fingers that never lift, so the pointer holds still while the
   button (another byte) works. A simulation with its motion.h gives just that (2000 of 2000), and none with the level
   taken again. Fix, untested on hardware: `docs/trackpad-wake.patch`, applied with the user's OK on branch `sleep-wake` (d4c8300) of that public repository; test build in trackpad-sleep-1.
   **That fix did not bring the cursor back (2026-12-27), so the explanation is wrong or not the whole of it.** Next build
   (609ab71, trackpad-sleep-2) also asks for raw mode again, and SleepLog (d20d6b3) records the raw reports. A USB stick
   was disconnected by the sleep and came back by itself: the NEC ports lose their power.
   **Second Sleep Log, 2026-12-27: the trackpad and its driver are innocent.** After the wake: raw mode, no errors, one
   finger, and the same resting level as before (it is not measured again). The branch `sleep-wake` is not needed. The
   driver calls CursorDeviceMove, and the mouse position does not change. In the ROM (MainCode 0x8992, 0x8a0e) moves are
   only added up; JCrsrTask (0x8EE) applies them, and the slot interrupt (0xbc90) calls it only for the queue at 0xD10,
   the main display's. Clicks do not pass there. Suspected, being measured: one of the two is wrong after the wake.
   SleepLog records both and tries three repairs.
   **Third Sleep Log: not that either.** 0xD10 and 0x8EE are the same as before the sleep; AttachVBL and calling the
   cursor task by hand (6 to 8 times, a finger on the pad) move nothing. So the fault is in what the task reads: the
   cursor record or the device records (ExpandMem + 0x1E0), or the placement routine (0x2054 + 0x390).
   The next SleepLog dumps them and tests one step at a time.
   **CAUSE FOUND, fourth Sleep Log, 2026-12-27.** The wake replaces every cursor device: the list had four before the sleep,
   and after it three, all at new addresses, without the trackpad's (002F0920). The Trackpad Driver is not told and goes
   on moving the old record, in memory already freed. A Magic Mouse paired over Bluetooth works after the wake, as it is
   set up again. A device made after the wake (TEST 4) moved the cursor at once: asked for 40, 30, moved 94.47, 70.86,
   the same ratio. So the video driver and the ROM need nothing for this. Who empties the list was not looked up.
   Fix in MacOS9-Trackpad, branch `sleep-wake`: each report looks for the device in the list (CursorDeviceNextDevice,
   0x8414, only walks it); if it is gone, a silent notification leads to system task time, where a new one is made.
   This replaces both earlier attempts there. **PASSED on the iBook, 2026-12-27** (bb459e8): the trackpad works after the wake.
   Also seen: the Magic Mouse does not wake the iBook, and a USB stick is disconnected by the sleep, with an alert.
   **USB wake, 2026-12-27, PASSED on the iBook** (one sleep): the Magic Mouse woke it, and the USB stick stayed connected,
   without an alert. From mini-9, `usbwake.c` now arms the NEC controllers (D3, PME on; on the mini
   they then keep their state) and Intrepid's ports (FCR3 / FCR1 around MPCpuPlugin(12,3), hooked in via-pmu-99's data
   at 0x124). Only ports with a device are armed. A Bluetooth device also needs "Allow Bluetooth devices to wake this
   computer" in the Bluetooth panel, which turns on the module's own remote wakeup. In the log: both NEC
   controllers kept their state (lost 0), the stick's port reads 103 before and after; the resume bit of Intrepid's first
   port was set (FCR3 0F4F0040), and both its ports are in use, so the Bluetooth module is most likely on it. The hook
   was found outside the system heap. Not tested: wake by key and by trackpad with this ROM, a gamepad, repeated and
   long sleeps. ROM in sleep-usb-1, .bin sha256
   4da70258....
   **Reported by the user after that, 2026-12-27:** (1) the way back is slow: desktop and empty windows for some seconds;
   (2) with a mouse and a gamepad paired, Bluetooth is dead after the wake until a restart; AirPort goes on working.
   SleepLog now times the power handlers, its own turns and a disk read after the wake; BTCheck (built here by
   `btcheck.yml` for the driver 8634a2c, whose log layout 18.7's BTCheck does not know) is to be run while Bluetooth is
   dead. ADBReInit at the wake is what deletes the cursor devices, as the Bluetooth project had found before.
   **Measured, 2026-12-27.** Everything but a touch of the trackpad wakes the iBook (its button does). With a gamepad
   (8BitDo) linked it woke at once by itself: BTCheck's first packet, 3 ms after the sleep demand, is the pad's. Bluetooth
   then: commands are answered, but one bulk read stays posted for good, without an error; why is not known.
   `bluetooth/sleep.patch` (branch `sleep` in the local MacOS9-Bluetooth, not pushed): at the demand, links of gamepads and
   sound devices are closed, waiting 0.6 s at most (a pad should wake the Mac by calling; headphones are called back);
   a second after the wake, reads that completed nothing are taken back and posted again. Not tested yet.
   **Its first test, 2026-12-27, as the user tells it:** the iBook stayed asleep with mouse and gamepad
   linked, and the mouse woke it. The gamepad did not wake it, and did not answer after the wake.
   BTCheck: after the wake the pad called three times, each ending in Connection Complete 0x10 (not accepted in time).
   With the pad gone the driver's own scan check sent Read_Scan_Enable just before the sleep; its answer never came, and
   BTstack, which sends one command at a time, waited for good. The patch now waits for a pending answer before the sleep,
   sends no scan check around it, and 1.5 s after the wake gives BTstack its command credit back.
   **PASSED on the iBook, 2026-12-27** (`sleep-bt-2`): the pad wakes the Mac and everything works after it.
   **The slow way back is not the hardware or the disk:** the timed power handlers end 0.6 s after the first one, a disk
   read takes 1 ms, but SleepLog's first turn came at 24 s. The Expert's wake notice seems to come some 22 s before it (from the
   ticks of two logs). SleepLog now writes "Sleep Photos": the stack four times a second during that wait.
   **First photos:** all in the Finder's time. 0.6-1.6 s kauai-ata waits for the disk; 2.4-10.1 s MPDelayUntil over and over, on
   a stack in the system heap; 10.9-12.9 s a loop reading the time, same stack; 13.1-15.1 s MPDelay on the Finder's stack;
   16.9-21.4 s a loop on TickCount in code in the system heap (not in the user's sources nor in Mac OS 9.2.2's images here);
   21.9-23.6 s a loop reading the time. "PHO2" photos also take the interrupted stack and the code's pages; they show:
   13.1-15.1 s a program in OTBind, waiting for the network (WaitForSyncDone). 16.9-21.6 s DAVE's NetBIOS (.NetBIOS_drvr), up
   to 5 tries, each waiting half a second longer. 10.6-12.9 s and 21.9-23.6 s one and the same wait function; it looks like SsbSpinUs
   of the AirPort Extreme driver, which is unloaded at every sleep and loaded again.
   **All of it named, 2026-12-27** (`sleep-time-2`; first turn at 26.7 s). Open Transport reloads its drivers with the Finder waiting:
   - 2-4.4 s AirPort Extreme 3.0 starts, with a scan of 13 channels (1.7 s) to pick the network;
   - 5.1-13.1 s **gmac_lanLib**, the Ethernet driver in the ROM, waits for a cable that is not there: up to 16 x 0.2 s for the
     autonegotiation, then 200 x (10 ms + a PHY read) for the link (limit at code offset 0x24AC, `cmpwi r31,200`). That it was not
     this driver, as first written, was wrong: its DelayForHardware ends in MPDelayUntil. Not AppleTalk: its control panel is
     set to AirPort Extreme. Who opens the port is not known. The 1 s timer task (0x509C) reads no PHY register, so it is not
     known whether a cable plugged in after the open is noticed: check that before shortening the wait in the ROM;
   - 13.4-18 s a program's OTBind waits for TCP/IP; 19-24 s DAVE's NetBIOS;
   - 24.6-26.3 s the AirPort driver's one-shot scan for the network list, 5 s after its join.
   `airport/wake.patch` (local branch `wake-fast` on upstream 3.0, not pushed) drops both scans after a wake.
   **`sleep-net-1`: first turn at 22.5 s instead of 26.7**, network fine. The one-shot scan was gone; the first was not: 120 ms
   on the last channel heard no known network, so all 13 were scanned. `sleep-net-2` listens up to 5 x 120 ms there, stopping at the
   first hit, and its ROM (`tools/patch_gmac.py`) waits 1 s, not 4, for the Ethernet link. The PHY's link speed is read only when the
   port opens, so a cable plugged in later gained nothing from the long wait.
   **`sleep-net-2`: first turn at 19.4 s.** One dwell of 120 ms found the network, no scan at all; the Ethernet port took about 5 s
   instead of 8; Bluetooth came back. What is left: disk 1.9 s, Ethernet, AirPort, 8.9-12 s OTBind, 14.1-19 s DAVE's NetBIOS, which
   asks for a name up to 5 times and waits 0.5 s longer each time (loop at 0x142AC00 in that log).
   `video/radeonwake.c` (GPL-2.0), `video/usbwake.c` (ISC, from mini-9), power handler in `video/snowy.c`, `waketest/`
   (Control 201 runs the display's sleep and wake with the Mac awake; Status 202 only reports).
   - Reviewed against Linux and mini-9. Test only: a chip that still runs is put on the PCI clock before its PLLs stop
     (`ClocksFromPCI`); Linux only ever restarts a chip that lost its power.
   - The driver opens early: `AddDevicePowerHandler` before `InitPowerMgrGlobals` would write to low memory, so the
     driver waits for a sane pointer at 0xD18 and tries again at each Control call.
   - Test ROM: only snowy.pef differs from the ROM in use; via-pmu-99 is the original, so real sleep stays refused.
     sha256 of the .bin 4c63c0e2...; the ROM before it 6214225d....
   The iBook's keyboard and trackpad are on usb@1A (Intrepid); usb@1B, usb@1B,1 are the NEC's OHCI, usb@1B,2 its EHCI. A
   PowerBook5,4 (same CPU, Radeon 9700) sleeps and wakes under OS 9 with MacOS9-Sleep-Assistant 1.1, a patched ROM and a
   patched CPU plugin; there ATI's own driver restarts the chip once its PCI settings are back.
4. Only then a first sleep test, with the plugin in. Until then: lid open, no Sleep.

## Battery test and the second lost answer (2026-12-27)

Two sleeps on battery: everything came back but the gamepad, after the second one. The BTCheck log taken then names it: last command
sent 0x0C19 (Read_Scan_Enable), its answer never came, no command credit left, and 18 calls of the gamepad all ended with 0x10.
The driver asks that question every 5 s while the last device to connect is away; only the log uses it. `sleep-bt-2` held it back
until 1.5 s after the wake, and that was not enough. Now it is not asked again once answered, and a command without an answer for 3 s
is given up at any time (`BT_CommandWatch`). Why the answer is lost that late is not known.
**`sleep-bt-3` PASSED**: three sleeps in one session, woken by key, mouse and pad; the pad came back each time (Start, wait a few seconds).

## The volume after a wake (2026-12-27)

After one of those three wakes the sound was loud; opening and closing the Sound panel put it right. The sound extension scales the
volume itself and forgets it whenever nobody has it open; then it reads its preference, and if that fails it stays at full. Suspected,
not proven. `audio/volume.patch` (local branch `sleep-volume` of MacOS9-Audio) keeps the volume in the system heap and lists what set
it (SoundCheck writes the list to "Check Log"). If the list shows "volume set" with a high value, the Sound Manager did it instead.

The sound extension with that patch: no loud wake seen in the user's test (2026-12-27).

## AirPort log files off (2026-12-27)

`airport/wake.patch` now also stops "AirPort Driver Log" and "AirPort Scanner Log" (build with AP_LOG_FILES=1 to have them again). The
port scanner itself stays: it registers the port. Not in the patch: the control panel still names the log when the card fails.
