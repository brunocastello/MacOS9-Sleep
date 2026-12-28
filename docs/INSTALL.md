# What a user has to install for sleep

Only for the iBook G4 mid 2005 (PowerBook6,7) with Mac OS 9.2.2. The Mac OS ROM file stays the one of the installation.

1. **`Apple CPU Plugins` in `System Folder:Extensions:Multiprocessing`: required, and in our changed version.**
   - What it is: Apple's file (4.0.1) with the code that puts the processor to sleep and wakes it.
   - Without it: Mac OS 9 starts normally but always refuses to sleep ("some system software is missing").
   - With Apple's original file: the Mac is expected to hang while starting. Mac OS 9 does not know this processor (MPC7447A) and takes it for a
     7455, which has a temperature sensor; the 7447A has none, and the plugin waits for its answer for ever.
   - Ours: `tools/patch_cpu_plugins.py` changes three words of Apple's file so that the sensor is never read. Nothing else changes.
   - If the Mac does not start: hold Shift, or start from a CD, and take the `Multiprocessing` folder out.
2. **`Sleep Support` in Extensions.** Everything else: the ROM's drivers, USB, the Ethernet wait. It does not contain or replace item 1.
   With Sleep Support but without the plugin the Mac just goes on refusing to sleep.
3. **`Monitor Support` in Extensions**, from [MacOS9-Video](https://github.com/brunocastello/MacOS9-Video) (use the latest release of both): the screen driver, the brightness keys, and what Sleep Support needs to start the
   graphics chip again. Without it Sleep Support changes nothing and the Mac refuses to sleep. Keep the names of the two: Monitor Support must load first.
   The Mac OS ROM file stays the one of the installation. If the screen fails at startup, hold Shift: the ROM's basic driver goes on.
4. For everything to come back after a sleep: our versions of Trackpad Driver, USB Bluetooth Support (with "Allow Bluetooth
   devices to wake this computer" on), AirPort Extreme Driver and Sound Support (it replaces "iBook Sound": remove that one).

With the lid closed only opening it wakes the Mac. If a Bluetooth or USB device wakes it after the lid was closed on its sleep, it goes back to sleep by itself after about half a minute.
