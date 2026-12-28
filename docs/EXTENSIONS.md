# Plan: from the ROM to extensions

Wanted by the user (2026-12-27): the ROM as close as possible to the unsupported-G4 one; the CPU plugin in the
Multiprocessing folder; a sleep extension ("Sleep Assistant" proposed) and a video one. Names must be generic, not "iBook": the user wants the project to cover other Macs without
official Mac OS 9 support. So the code needs a table per machine and must do nothing on one it does not know. Not started, and
nothing below marked "to find out" has been tried. Starts only once sleep is stable with the ROM.

| Today in the ROM | Goes to | How |
|---|---|---|
| via-pmu-99, 27 words | sleep extension | patched in memory at startup, as mini-9 does with the same driver |
| screen driver's two hold calls, 4 words | sleep extension | release that one hold in memory; to find out: only its own |
| NativePowerMgrLib, display sleep with a hold | probably nowhere | only needed while real sleep was refused; to find out |
| `usbwake.c` | sleep extension | already separate |
| `radeonwake.c` (GPL-2.0) | sleep extension | leaves the video driver free of GPL code |
| `snowy.c` (resolutions, colours, light) | video extension | an 'ndrv' file in Extensions; to find out: does it replace the running driver? |
| backlight-2.1.1, "NVDA" to "ATY," | video extension, or stays | it is matched early in startup; to find out |

Order: 1 sleep extension with the video still in the ROM; 2 video extension; 3 the original ROM again.
The two talk through private Control calls: the card must not be touched while it has no power.

## Ethernet wait (`tools/patch_gmac.py`, added 2026-12-27)

In the ROM only to test it quickly; like the rest, it has to leave. It changes one word of `gmac_lanLib`, the Ethernet driver in the
ROM (unchanged from the Unsupported G4s disc; its PEF is dated 2003-04-03; no source found). Two ways, the user is fine with
either: an extension that carries the changed driver, if Open Transport prefers it over the ROM's (to find out), or one that
changes the word in memory. The wake with an Ethernet cable plugged in is not tested.

## Decided by the user, 2026-12-27

- The ROM goes back to exactly the one that the installation brings (Unsupported G4s disc, sha256 135ec17e...), not just close to it. So
  every row marked "or stays" above needs a home outside the ROM.
- Files that already exist keep their names: "AirPort Extreme Driver", "USB Bluetooth Support", "iBook Sound", the Trackpad Driver, and
  Apple's CPU plugin file in Extensions:Multiprocessing.
- Names of NEW extensions are decided together with the user, before they are built. Needed: sleep, video, Ethernet. Proposed so far,
  not decided: "Sleep Assistant" for sleep and "ATI Video" for video (generic names, not "iBook"; a friend's extension is also called
  "Sleep Assistant"). Nothing proposed for Ethernet.

Ethernet, after the user asked why it should be an extension of its own: proposed to have none. It is one word, so the sleep extension changes
it in memory; if that proves impossible, drop it (the wake is about 3 s longer, nothing else is lost).

Names decided by the user (2026-12-27): **"Sleep Support"** and **"Monitor Support"**. Monitor Support comes last. It must also remove the
phantom second display, and enable the second output only when a monitor is really plugged in. The user still has to find the
video adapter, so that part cannot be tested yet.

"iBook Sound" is to be renamed **"Sound Support"** (user, 2026-12-27). Not done yet; on the Mac the old file has to go when the new one comes.

## Step 1 written: Sleep Support 1.0d1 (2026-12-27), not yet run on the iBook

`sleepsupport/`: `loader.c` (68K INIT) puts the PowerPC part (`support.c`, `usbwake.c`) from a resource into the system heap and
calls it once; `tools/mkext.py` makes the file. In order: is the Mac in the table; via-pmu-99 through the Power Manager's own pointer, all 27
words as expected; our screen driver present; the hook around the CPU's sleep; an entry in the sleep queue, which is called before any device
(it readies the USB controllers); the words; the Ethernet word in the property `lanLib,AAPL,MacOS,PowerPC`, from which Open Transport is
expected to load the driver again at each wake (to be confirmed by the time of the way back); last, the generic screen driver's hold.
If anything is not as expected nothing is changed, and the Mac refuses to sleep as before. Gestalt 'SlpS' tells how far it came; SleepLog writes it.
- The ROM for it has via-pmu-99, the generic screen driver, NativePowerMgrLib and gmac_lanLib as in the original, and still the video:
  snowy.pef (without usbwake.c) and backlight's "ATY,". sha256 of the .bin 046ae578.... `radeonwake.c` is still in snowy.
- On the ROM used until now the extension finds the words changed already and does nothing (state 5).
- Tested in QEMU (mac99, on a copy of the user's disk) with that ROM: starts, stays resident, 27 words, property changed, its sleep routine is
  called and returns. Not testable there: the hold, our screen driver, a real sleep.

**Step 1 PASSED on the iBook (1.0d1, 2026-12-27):** state ready, hold 1 -> 0, a real sleep and wake, everything back. Only the way back took 22.1 s
instead of 19.4: the Ethernet word had been changed in a copy that nobody uses. The photos show the running driver in the system
heap (0x1DD4A0) still waiting 200 times; it is there before extensions load. 1.0d2 changes every copy in the system heap.

**1.0d2 PASSED (2026-12-27):** way back 19.0 s, two copies of the Ethernet driver changed (0x114F20, 0x1DD4A0). Sound Support in use, sound fine.

**1.0d3, not yet run on the iBook:** the graphics chip moved into Sleep Support (`display.c`, `radeonwake.c`), so the extension is GPL-2.0 and the
screen driver holds no GPL code and no power handler. The two meet through `video/partner.h`: at startup the extension asks the driver
(Status 203) for the addresses and four routines. The ROM (sha256 of the .bin 6ba2dabc....) differs from the original in snowy.pef and
backlight's "ATY," only. That ROM needs 1.0d3: with 1.0d2 nothing would start the chip again after a sleep. The other way round,
1.0d3 on the older ROM refuses to sleep (state 11). WakeTest is gone (git history has it).

**1.0d3 PASSED on the iBook (2026-12-27):** the chip lost its power and was started again by the extension; way back 19.0 s.

## Monitor Support: what is known (2026-12-27)

- **An extension can replace the running screen driver.** A probe (git history: `monitorprobe/`) in QEMU, with the iBook's original ROM drivers: while extensions load,
  `ReplaceDriverWithFragment` (DriverLoaderLib) returned 0 for the main display's driver, its entry point became the new one, it
  answered cscGetCurMode with the same mode, base and resolution, and the Mac went on to the desktop. There it was the same driver
  as before, loaded from the extension; on the iBook ours takes over from the ROM's generic one.
- To find out on the way: does the picture survive our driver's change from tiled to plain rows at that moment; do the saved colours and
  resolution come back, as the system read them while only the generic driver was there.
- The light driver looks for the screen with "NVDA" once, early. Its copy in the Name Registry can be corrected in memory and put in
  place of the running one with the same call, without carrying Apple's code. Not tried.
- The phantom display: nothing about it was tried. The user still looks for the video adapter.

## Monitor Support 1.0d1 (2026-12-27), not yet run on the iBook

`monitorsupport/`, with the loader of Sleep Support and snowy.pef as its resource 'ndrv' 128. Delivered with the installation's ROM, byte for byte
(data fork sha256 135ec17e....), so nothing of ours is left in the ROM. Sleep Support stays 1.0d3.
- QEMU with that ROM and `vga-ndrv?=false`, so that the ROM's generic driver (COFB) runs the screen as on the iBook: replaced without an error, same address,
  Sleep Support ready after it. The versions for the iBook change nothing there (state 1). Not testable there: snowy.c taking over, the light.
- The generic driver's hold on sleep does go when it is replaced (1 -> 0); the extension lets go only if it did not.
- Light: backlight 2.1.1 repeats its search at every request until it finds a display, so changing its "NVDA" in memory (data+0xEBA) is enough.
- The Display Manager does not know the generic driver's resolution (0x3F) in the new driver and later takes the driver's default:
  640x480 with QEMU's, 1024x768 with ours. So a smaller resolution or fewer colours chosen by the user may not come back at startup. Open.
- `monitorcheck/` (MonitorCheck, log "Monitor Log") tells what the Mac knows of the second output, for the phantom display: one log without
  a monitor, one started with a monitor. The user has found the adapter.

**1.0d1 on the iBook (2026-12-27):** with the original ROM: state ready, same picture address (98008000), hold 2 -> 1 -> 0 after Sleep Support, light driver
corrected. Two Monitor Logs, without and with a monitor (their files are not in the repository). What they say of the second output, ATY,Snowy_B:
- Open Firmware's "display-type" is NONE without a monitor (800x600 in the node, the CRTC off) and CRT with one (640x480 at 60 Hz, CRTC2 running,
  picture at 99008000, 32 bits); the monitor shows OS 9's picture through the generic driver. The node has no EDID in either case.
- 1.0d2 takes the screen away when it is NONE (`DMRemoveDisplay`); in QEMU with two cards 2 screens -> 1, and it stays so. The generic driver stays open.
- Wanted by the user next: our driver for the external monitor too, all colour depths, and the resolutions from the monitor's EDID instead of
  a fixed list, up to the largest possible. MonitorCheck now reads the EDID over the cable (`video/ddc.h`), and the clocks.
  The chip has 32 MB, the second picture starts at 16 MB: 2560x1600 fits in millions, 3840x2160 only in thousands.
- Not looked at yet: a sleep with a monitor connected.

**1.0d2 on the iBook (2026-12-27, with a 17" monitor of unknown make on VGA):** both screens work. Reading EDID over the cable works (the panel's own came back whole on
the wires at 0x64), but this monitor does not answer on 0x60, nor did it answer Open Firmware. Clock reference 27 MHz (checked with P2PLL: 12, 0x500B3 = 25.17 MHz).
Fault seen by the user: during startup the "Mac OS 9.2" window disappears and leaves a gray screen. Not from taking the second screen away (filmed in QEMU: the
window stays), so from snowy.c filling the screen with gray when it found no memory to keep the picture in.

**Monitor Support 1.0d3 with Sleep Support 1.0d4, not yet run on the iBook; they belong together:**
- The takeover shows a copy of the picture from unused memory of the card while the rows are put in order: nothing is filled with gray, no memory of the Mac is needed.
- `snowy2.pef`: snowy.c built with SECOND_OUTPUT, for ATY,Snowy_B, 'ndrv' 129, named .Display_Snowy_2. 256 colours, thousands, millions; every resolution is a timing.
  `video/modes.c`: the list comes from the EDID (detailed timings, CEA block, limits) and the standard timings that lie within it; without an EDID the common ones up to
  1920x1200, where those above 1024x768 are marked "to confirm". `tools/test_modes.c` runs in CI; for 640x480 it gives Open Firmware's own register values.
  Largest: 2560x1600 in millions, 3840x2160 at 30 Hz in thousands (16 MB). A guess, to be seen on hardware: GRPH2_BUFFER_CNTL at high data rates.
- The palette registers serve both outputs (DAC_CNTL2 bit 5): each driver now selects its own first. With a monitor connected the panel's colours went to the monitor before.
- Byte swapping: the panel uses SURFACE_CNTL, the second output a surface region with its own swapping, so both depths are independent.
- Sleep: both drivers save and restore their picture; Sleep Support calls the second one too. Not testable in QEMU, like all of the above except the installing.

**Monitor Support 1.0d3 + Sleep Support 1.0d4 on the iBook (2026-12-27): PASSED.** The startup window stays. The external monitor runs 1920x1080 in thousands from our driver
(CRTC2 00EF0112/04370464, P2PLL 0C/10084, GRPH2_BUFFER 20483C3C, region 0 = 035000F0), although it gives no EDID. The chosen resolution comes back after a restart.
A sleep with both screens came back well. Open, both seen by the user:
1. The colours of the startup window change while extensions load ("the colour depth changes"). Not looked at. First suspect: at the takeover the extension hands the generic
   driver's gamma table to ours and loads the palette, which Open Firmware had set otherwise; compare the palette (PALETTE_INDEX/DATA) before and after,
   and what depth/gamma the Display Manager sets later (Diag records of snowy.c).
2. After one sleep the sound volume came back loud, and went to the set value only when the Sound panel was opened. Same fault as in FINDINGS.md "The volume after a wake",
   believed fixed in Sound Support (branch sleep-volume of MacOS9-Audio); SoundCheck's "Check Log" lists what set the volume.

**Answers of the user, and Monitor Support 1.0d4 (2026-12-27, not yet run on the iBook):** the phantom display is gone without a monitor. The startup window begins dark and gets
lighter (so not the depth): the generic driver holds "Mac Standard Gamma" in its code, but presumably cannot load it into this chip, so the palette stays as Open Firmware left it,
until ours loads the table. The light one is right. Before the extension loads nothing can be done with the original ROM, so our driver now only keeps
the table (`gammaWaits`) until Control 204; the extension sends that from a Notification Manager response, which runs with the first application. In QEMU: extension at tick
958, window gone about 1024-1067, response at 1455 with the desktop already there, so the desktop may be dark for a moment. QEMU's driver answers 204 with -50, ours is untested.
MonitorCheck now lists the requests to our drivers with their ticks.
Loud volume after a wake: twice so far, once without and once with the external monitor. The Sound Support in use has the event list; SoundCheck reads it (before a restart).

**Monitor Support 1.0d4 withdrawn (2026-12-27):** the user prefers the gamma table in the middle of startup, as in 1.0d3, to a dark window all the way. The code is back to 1.0d3.

**Sound Support, the loud volume (2026-12-27, not yet run on the iBook):** cause deduced, not measured. The driver read its stored volume when something first opened it after
startup, and while that failed it stayed at FULL until a later open (the Sound panel) read it. Our tests restart and sleep at once, so the first open can be at the wake.
A mute set in that state even made the full volume the remembered one. Now it is read when the component registers, while extensions load; while unknown the volume is a quarter,
is never remembered or saved, and every open tries again. In QEMU (build with SOUND_EMULATOR): stored volume read at tick 1020, before any sound.
Ruled out by reading code: Energy Saver only mutes and restores; the Sound Manager keeps a volume only until the next open; the codec is always set to unity.

**The loud volume: the cause above was WRONG (2026-12-27).** The user's Check Log after a loud wake: volume read at startup (0x00200020), nothing set it, and the device had been
open since tick 1825, through the sleep. So the codec was not set up again after losing its power; the Sound panel cured it by a close and open. Sound Support now sets the codec
up again at sleepWakeUp (sleep queue entry while the hardware runs) and notes "going to sleep" and "awake" in the list. QEMU: the entry is called both ways; the codec itself is untested.

**Which gamma is right (2026-12-27):** the panel's EDID says 2.2 (byte 23 = 0x78); Mac OS 9 expects 1.8. Without a table 2.2, too dark; "Mac Standard Gamma" (exponent 0.70, for tubes)
gives 1.54, too light. Monitor Support 1.0d5 loads its own table, exponent 1.8/2.2, middle value 0x91; for the external monitor too. MonitorCheck shows the middle value in use, in case Mac OS
puts another table in later. Not yet run on the iBook.

**Gamma, the lid, version 1.0 of both extensions (2026-12-27, not yet run on the iBook):** with 1.0d5 the colours changed twice, at our table and again when Mac OS set its standard
one at the desktop. The user finds the first, dark look right, and it is what the panel's 2.2 gives. So the driver takes Mac OS's standard table as "no correction"; any other
table is used as it is; the extension sets none. The lid: a Bluetooth mouse woke the Mac while closed. Now the USB controllers go to sleep without a wake request if the
lid is closed already; if it is closed after that, our wake handler (PMEnqueueWakeHandler, answer 2) sends the Mac back to sleep and takes the request back. It gives up after 50
times in one sleep. The plugin's IsClamshellClosed tells the lid's state. In QEMU the handler registers and the lid reads as open; a closed lid cannot be tried there.
Monitor Support's source is now in MacOS9-Video.

**Sleep Support 1.0 on the iBook, first try (2026-12-27):** gamma right, icons approved. The lid: closed, the mouse moved; the sleep light paused and went on pulsing, so the Mac woke
and was sent back; then opening the lid did not bring it back. No log (restarted). Causes deduced, not measured: (1) the Bluetooth module is on Intrepid's own controller (see
FINDINGS), which was still allowed to wake the Mac and was then left resuming in the second sleep; (2) the PMU may call the lid closed for a moment after it opens, and our handler
then sent the Mac back with nothing left to wake it. Now: no USB controller may wake it if the lid is closed (asked again as each one goes to sleep); the handler sends it back only if USB
asked for the wake and the lid stays closed for 1.5 s, once in a sleep, with Intrepid's controller suspended again. SleepLog shows the PMU's wake cause and the lid.

**Second try on the iBook (2026-12-27):** with the lid closed first, all right as far as reported. Asleep by the menu, lid closed, mouse moved: the light paused and went on pulsing; at opening the lid
the light went out, so the Mac woke, but hung with a dark screen. So the wake after a second SleepCore in one sleep hangs (why is not known), and the wake handler is gone. Instead: a wake that ends
with the lid closed is finished, and 5 s later the Finder is asked to sleep ('fndr' 'slep', as in its dictionary), at most 3 times in a row; that sleep begins with the lid closed, so USB cannot end it.

**PASSED on the iBook (2026-12-27):** asleep by the menu, lid closed, mouse moved: it wakes, goes to sleep again by itself, and the mouse no longer wakes it; the lid does. Lid closed first: right too.
Once it stayed awake until the closed lid was pressed; the sensor or latch of this old iBook is suspected. The volume came back loud once more, so Sound Support 1.1 sets the codec and the DMA up again
1, 4 and 12 s after a wake; not loud in the tests since. Its source is in MacOS9-Audio only; the patch that was here is gone.

**Sleep Support 1.0.1 and Trackpad 1.4 (2026-12-28), five and six sleeps on the iBook without a fault:** the trackpad died and the sound came back loud after some sleeps. The logs showed a second sleep one tick
after a wake: the last step of a wake, the Power Manager's WaitForClamshellOpen, sleeps again while the lid reads as closed. Its first question after a wake is now answered "open" (LidForPowerManager; it
was needed twice in the last test), and the lid is judged 20 s later, when the Finder is free. After two sleeps close together the trackpad (05AC:030B, alone in its USB device) answered nothing at all, not even
GET_STATUS. Which of these cured it is not known: the USB pads are suspended in sleeps with the lid closed too, and the driver sends the pad nothing once a sleep has begun. If the pad is lost all the same, the
driver resets its port; that has not been needed yet, so it is untested. Closing the lid of a Mac that sleeps already can wake it for a moment.
