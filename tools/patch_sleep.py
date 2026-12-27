#!/usr/bin/env python3
"""Prepare two ROM drivers for real sleep on the iBook G4 (Intrepid). NOT TESTED on hardware yet.

    patch_sleep.py <folder with tbxi's Parcels.src>       (files changed in place)

Do not put a ROM built with this next to the CPU plugin until the screen and USB are ready to wake:
with both in place nothing holds real sleep back any more.
"""
import os, struct, sys

# The ROM's generic screen driver holds sleep back while it is open, here on the second output, ATY,Snowy_B.
# The driver and the output stay; only its two hold calls go. Always both: a release alone would free
# a hold that belongs to via-pmu-99.
GENERIC_VIDEO = (                       # code offset, old, new
    (0x5b28, '48000791', '60000000'),   # open:  bl PMBridgeAcknowledge(1)
    (0x5b2c, '80410014', '60000000'),   #        its reload of r2, which only the call's glue had saved
    (0x5b58, '48000761', '60000000'),   # close: bl PMBridgeAcknowledge(0)
    (0x5b5c, '80410014', '60000000'),
)
# via-pmu-99 turns the I/O chip off with KeyLargo's bits, which stop clocks Intrepid still needs. These offsets and
# values were worked out and proven on the Mac mini G4 (mini-9, src/ndrv/sleepfix.c, same driver and same chip); they
# leave what Linux's intrepid_shutdown clears.
POWER_PLUGIN = (
    (0x19bc, '3ca010cc', '38a00000'),   # FCR0 set 10CC0000 -> nothing
    (0x19d0, '3fac0114', '3ba00070'),   # FCR0 clear 01138070 -> 70
    (0x19d8, '3b601000', '3b600000'),   # MBCR set 1000 -> nothing
    (0x19e4, '3980346a', '39803400'),   # FCR1 clear 2D9A346A -> 009A3400
    (0x19ec, '3f0c2d9a', '3f0c009a'),
    (0x1a48, '3860346a', '38603400'),   #   (other model) 6D9A346A -> 009A3400
    (0x1a4c, '3c636d9a', '3c63009a'),
    (0x1a5c, '3f800200', '3b800000'),   # FCR2 set 02000000 -> nothing
    (0x1a60, '3b600002', '3b600000'),   # FCR2 clear 2 -> nothing
    (0x1aa0, '3920000e', '39200000'),   # FCR3 set PLL shutdowns -> nothing
    (0x1aa8, '3920001e', '39200000'),
    (0x1ac0, '61230080', '61230000'),
    (0x1acc, '61230081', '61230000'),
    (0x1ae0, '418a000c', '4800000c'),   # FCR3 clear: always the full path,
    (0x1aec, '3920ff00', '3920f600'),   #   with F600
    (0x23e8, '4bfff4f5', '60000000'),   # leave the AirPort slot's GPIOs alone
    # FCR5, which only Intrepid has, is not saved. It takes the place of MBCR (offset 34), which only KeyLargo needs:
    (0x2388, '81280034', '8128004c'),   # saved before the CPU sleeps
    (0x25a0, '900c0034', '900c004c'),   # put back with the rest
    # and is also put back at once when the CPU wakes, since the VIA takes its clock from it. The code sits in the
    # debugging name after TurnOffWirelessCardSlot, which never runs.
    (0x240c, '7c7d1b78', '4bfff569'),   # mr r29,r3 -> bl 1974
    (0x1974, '00002041', '7c7d1b78'),   # mr r29,r3
    (0x1978, '80030001', '819f0000'),   # lwz r12,0(r31)
    (0x197c, '00000094', '818c0024'),   # lwz r12,24(r12)     the FCRs' base
    (0x1980, '00175475', '8001004c'),   # lwz r0,4c(r1)       the saved value
    (0x1984, '726e4f66', '900c004c'),   # stw r0,4c(r12)
    (0x1988, '66576972', '7c0006ac'),   # eieio
    (0x198c, '656c6573', '800c004c'),   # lwz r0,4c(r12)
    (0x1990, '73436172', '4e800020'),   # blr
)

def patch(path, patches):
    d = bytearray(open(path, 'rb').read())
    if d[:12] != b'Joy!peffpwpc':
        sys.exit(path + ': not a PEF')
    code = struct.unpack('>I', d[60:64])[0]
    for off, old, new in patches:
        at = code + off
        if d[at:at + 4].hex() != old:
            sys.exit('%s: unexpected code at %#x: %s' % (path, off, d[at:at + 4].hex()))
        d[at:at + 4] = bytes.fromhex(new)
    return bytes(d)

folder = sys.argv[1]
done = [(os.path.join(folder, name), patches) for name, patches in
        (('Non-existent hardware-0.0d0.pef', GENERIC_VIDEO), ('via-pmu-99-1.2.pef', POWER_PLUGIN))]
done = [(path, patch(path, patches), len(patches)) for path, patches in done]     # check everything, then write
for path, data, count in done:
    open(path, 'wb').write(data)
    print('%s: %d words' % (os.path.basename(path), count))
