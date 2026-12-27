# Building the ROM file (screen light fix)

Base: Mac OS ROM of the Unsupported G4s disc, sha256 135ec17e..., data and resource forks. Needs `tbxi` 0.13.
The resource fork must be on the file when it is dumped, or the Classic libraries after the parcels are lost.

1. `tbxi dump -o src "Mac OS ROM"`; delete `src/Parcels`.
2. `src/Parcels.src/backlight-2.1.1.pef`: "NVDA" at 0x32c7 becomes "ATY,".
3. Copy `snowy.pef` into `Parcels.src`; in `Parcelfile`, before `prop flags=0x00008 a=cofb b=display`:

       prop flags=0x00009 a=ATY,Snowy_A b=display
       	ndrv flags=0x00006 name=driver,AAPL,MacOS,PowerPC src=snowy.pef.lzss

4. (Until 2026-12-27; now Sleep Support does these at startup, and these drivers stay original.) `tools/patch_dimming.py src/Parcels.src/NativePowerMgrLib.pef`: the display may sleep while real sleep stays refused.
   `tools/patch_gmac.py src/Parcels.src/gmac_lanLib.pef`: 1 s instead of 4 for an absent Ethernet cable.
5. `tbxi build -o new src`, then `tools/mkrom.py "Mac OS ROM.bin" new "Mac OS ROM" "Mac OS ROM"` (MacBinary; it
   checks that the libraries listed in `cfrg` moved intact).

Panel: family 8, EDID product 0x9c2a. Every brightness table of family 8 rises with the level (0, then about
66 to 255), so nothing needs inverting. The driver never goes below 0x20 while the light is on.
