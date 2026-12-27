# Function keys: raw analysis notes (static, untested)

Leading hypothesis: the PMU never gets the table of special functions. OS 9's loader (ADBOp 0x28, codes from the
keyboard node's F1..F7) was only found inside the PMU firmware update routine. Alternatives: "F-keys first" mode
(ADBOp 0x29), or events lost after the PMU. Tests in order: Keyboard control panel checkbox; Key Caps with and
without fn; then a small app sending both ADBOps. F12 (eject) is separate: the tree has no F12 property.

---

# F-keys, iBook G4 PowerBook6,7, OS 9.2.2 - static RE notes
DO NOT RUN find.py.DISABLED (unbounded PEF unpack exhausted RAM). Use run.sh watchdog. Image detached.
Tools: dis.py FILE TYPE ID OUT (68k), cmp.py, ref.py, dm.py
## Chain
devtree adb/keyboard F1..F7 -> PMU table: ADBOp $28 (listen r0 addr2) data {3,1,fkey,code}
  ROM "Mac OS ROM" rsrc gpch 500: setter fn 0x1824, UpdateFKeyMap 0x1878, wrapper 0x1b4e, only ref found 0x16ae
  inside PMU firmware ('pg&e') download fn 0x14f4 (skipped unless resource newer than PMU: 0x15c4-0x15cc)
  System gpch 500: 0x180c / 0x1860 / 0x1a30 / 0x16ae. gpch 501 has its own copy.
Fkey mode: keyboard reg 1 (talk $2D / listen $29): Keyboard cdev CODE 1 0x5ff4 / 0x6092
PMU -> ADB addr 7 handler $1F -> ADBS 1823 (ROM rsrc) table 0x266: 06..0C,02,03 -> aux keys
Keyboard jGNE 0: ID list 0x1e88 (c3 c4 c5 c9 ca cb cf); devtree path 0x1808, F12==8B|AA test 0x183c;
  F-key handler 0x1d6 (user aliases only, no brightness/volume); 0x1a88 = mach 406 && $2408 bit 27 -> skips F1-F6
via-pmu-99: InitEmbeddedKeyboardID 0xb0dc, RemapKeyboardID 0xb1b4 (c3/c4/c9 -> devtree keyboard-id)
