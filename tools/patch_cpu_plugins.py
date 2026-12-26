#!/usr/bin/env python3
"""Patch Apple CPU Plugins 4.0.1 so a MPC7447A does not hang on the thermal sensor.

    patch_cpu_plugins.py "<Apple CPU Plugins>" <output.bin>

Reads the resource fork and Finder info of the original file (macOS only) and writes a
MacBinary II file. The input is never modified. Apple's file is not distributed here.

The 7447A has no Thermal Assist Unit (Freescale erratum 2). NativePowerMgrLib asks the plugin
for the CPU temperature (selector 12, sub-command 7), and Core99Plugin polls THRM1 for ever.
The first two patches are those of github.com/sethkush/mini-9 (patch-cpu-plugin.py): no TAU
feature bit on the 7455 path. The third makes the read return 0 whatever CPU type is detected.
"""
import binascii, struct, subprocess, sys

PATCHES = (                     # code offset, old, new
    (0x700c, '61030cff', '61030cfb'),
    (0x7028, '61051cff', '61051cfb'),
    (0x6378, '40820010', '60000000'),   # bne (has a TAU) -> nop: fall into "return 0"
)

def find_core99(r):
    do, mo = struct.unpack('>II', r[:8])
    m = r[mo:]
    tl, = struct.unpack('>H', m[24:26])
    nt = struct.unpack('>H', m[tl:tl + 2])[0] + 1
    for i in range(nt):
        t, c, o = struct.unpack('>4sHH', m[tl + 2 + i * 8:tl + 10 + i * 8])
        for j in range(c + 1):
            e = m[tl + o + j * 12:tl + o + j * 12 + 12]
            if t == b'cpup' and struct.unpack('>h', e[:2])[0] == 4:
                return do + (struct.unpack('>I', e[4:8])[0] & 0xffffff) + 4
    sys.exit("no Core99Plugin ('cpup' 4) in this file")

def main(src, dst):
    r = bytearray(open(src + '/..namedfork/rsrc', 'rb').read())
    data = open(src, 'rb').read()
    info = bytes.fromhex(''.join(subprocess.check_output(
        ['xattr', '-px', 'com.apple.FinderInfo', src]).decode().split()))
    pef = find_core99(r)
    if r[pef:pef + 8] != b'Joy!peff':
        sys.exit('cpup 4 is not a PEF')
    code = pef + struct.unpack('>I', r[pef + 60:pef + 64])[0]
    for off, old, new in PATCHES:
        at = code + off
        if r[at:at + 4].hex() != old:
            sys.exit('unexpected code at %#x: %s' % (off, r[at:at + 4].hex()))
        r[at:at + 4] = bytes.fromhex(new)
        print('%#x: %s -> %s' % (off, old, new))
    name = b'Apple CPU Plugins'
    h = bytearray(128)
    h[1] = len(name); h[2:2 + len(name)] = name
    h[65:73] = info[:8]                     # type, creator
    h[73] = info[8] & 0xfe                  # Finder flags, not "inited"
    h[101] = info[9]
    struct.pack_into('>II', h, 83, len(data), len(r))
    h[122] = h[123] = 129
    struct.pack_into('>H', h, 124, binascii.crc_hqx(bytes(h[:124]), 0))
    pad = lambda b: bytes(b) + bytes(-len(b) % 128)
    open(dst, 'wb').write(bytes(h) + pad(data) + pad(r))

main(*sys.argv[1:3])
