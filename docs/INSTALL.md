# What a user has to install for sleep

Being written while the changes move out of the ROM file; so far only for the iBook G4 mid 2005 (PowerBook6,7).

1. **`Apple CPU Plugins` in `System Folder:Extensions:Multiprocessing`: required, and in our changed version.**
   - What it is: Apple's file (4.0.1) with the code that puts the processor to sleep and wakes it.
   - Without it: Mac OS 9 starts normally but always refuses to sleep ("some system software is missing").
   - With Apple's original file: the Mac is expected to hang while starting. Mac OS 9 does not know this processor (MPC7447A) and takes it for a
     7455, which has a temperature sensor; the 7447A has none, and the plugin waits for its answer for ever.
   - Ours: `tools/patch_cpu_plugins.py` changes three words of Apple's file so that the sensor is never read. Nothing else changes.
   - If the Mac does not start: hold Shift, or start from a CD, and take the `Multiprocessing` folder out.
2. **`Sleep Support` in Extensions.** Everything else: the ROM's drivers, USB, the Ethernet wait. It does not contain or replace item 1.
   With Sleep Support but without the plugin the Mac just goes on refusing to sleep.
3. The Mac OS ROM file: for now one with our video driver. It and Sleep Support belong together: always install both of the same delivery. In the end the one of the installation, with "Monitor Support" for the video.
4. For everything to come back after a sleep: our versions of Trackpad Driver, USB Bluetooth Support (with "Allow Bluetooth
   devices to wake this computer" on), AirPort Extreme Driver and Sound Support (it replaces "iBook Sound": remove that one).
