#!/usr/bin/env python3
"""Let the display sleep even while the Power Manager holds real sleep back.

    patch_dimming.py <NativePowerMgrLib.pef>        (changed in place; from tbxi's Parcels.src)

CheckDimTimer and CheckForUnDim ask PMBridgeSoftwareIsStillRunning and give up when it says yes. Here they
always read "no". The other callers (sleep, doze, the alert) are not touched, so real sleep stays refused.
"""
import struct, sys

PATCHES = (                     # code offset, old, new
    (0x88dc, '48010dcd', '38600000'),   # CheckDimTimer: bl PMBridgeSoftwareIsStillRunning -> li r3,0
    (0x88e0, '80410014', '60000000'),   # its reload of r2, which only the call's glue had saved
    (0x1f84, '48017725', '38600000'),   # CheckForUnDim: the same
    (0x1f88, '80410014', '60000000'),
)
p = sys.argv[1]
d = bytearray(open(p, 'rb').read())
if d[:12] != b'Joy!peffpwpc':
    sys.exit('not a PEF')
code = struct.unpack('>I', d[60:64])[0]
for off, old, new in PATCHES:
    at = code + off
    if d[at:at + 4].hex() != old:
        sys.exit('unexpected code at %#x: %s' % (off, d[at:at + 4].hex()))
    d[at:at + 4] = bytes.fromhex(new)
    print('%#x: %s -> %s' % (off, old, new))
open(p, 'wb').write(d)
