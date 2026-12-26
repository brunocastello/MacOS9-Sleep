# OS 9.2.2 sleep, iBook G4 - static RE notes
Offsets = code-section offsets in the unpacked PEF. file offset = off + delta
(NativePowerMgrLib +0x80, via-pmu-99 +0x890, MPLibrary +0xa0). Dumps: out/*.txt

## Tools
pef.py FILE... -o out | fn.sh out/X.txt Func... | nk.py NK {addr [n]|grep imm} | res.py rsrc... outdir
str.py rsrc... | strl.py rsrc ID | find.py | disp.py (plugin dispatch) | cmp.py | pvr.py

## Chain (no CPU plugin)
MPLibrary init 0x8a8/0x7xx: sets "MP fully initialised" if NK InfoRecord ver > 0x1ff (no plugin needed)
NanoKernel 0x490c-0x491c: MPCpuPlugin returns -0x7266 when no plugin registered
via-pmu-99 P99SecondaryInit 0x1348-0x1384: MPCpuPlugin(0)==-0x7266 -> PMBridgeAcknowledge(1); else data+0x648=1
NativePowerMgrLib: PMBridgeAcknowledge 0xe098 (counter globals+0x538); PMBridgeSoftwareIsStillRunning 0xdf20
 callers: CheckForUnDim 0x1f84, CheckCountDownTimer 0x29d4 (-> ShutDwnPower), CheckDimTimer 0x88dc (never dims),
 WeShouldDoze 0xa4e4, HandleDoze 0xab80 (returns -13038, does nothing), NotifyUser 0x110d0
 HandleSleepOrDozeAborted 0xc344 -> flag data+0x2538; PMIdleMind 0x31f4-0x3220 -> PowerNotification(0x10)
 System.rsrc STR# -20981 #16: "Your computer can't sleep because some system software is missing..."
No importer of PMBridgeAcknowledge found other than via-pmu-99/-2000 (and re-export stubs).

## Other
SleepGuts 0xc5f0, HandleSleep 0xbe3c, SleepRequestValid 0x9f38, PMSecondaryInit 0x1294
P99Sleep 0x2664, P99SleepCore 0x2290: PMU 0x7F 'MATT' (0x22cc-0x2348); MPCpuPlugin(12,3) at 0x2404 only if data+0x648
prim-info: via-pmu-99 RetrievePrimInfoTable 0xb03c (power-mgt node)
CPU plugins: retail image (v2.2) cpu/, restored image (v4.0.1, resource fork xattr) cpu4/
 Core99 4.0.1 probe 0x78bc-0x7a90: accepts Gestalt cput 0x108,0x10c,0x110,0x111,0x120 (not 0x112)
 v2.2 probe 0x33c0: only 0x108, 0x10c
mini ROM Bootscript spoofs model/compatible/cpu-version 80010201/prim-info (PowerMac10,x only)
