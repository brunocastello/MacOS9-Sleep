"""patch_gmac.py gmac_lanLib.pef : with no cable, wait 1 s for the Ethernet link instead of 4 s (every open, so every wake)."""
import sys
p=sys.argv[1]; b=bytearray(open(p,'rb').read()); o=0x80+0x24ac
assert b[o:o+4]==bytes.fromhex('2c1f00c8'),'not the expected driver'     # cmpwi r31,200
b[o+3]=50; open(p,'wb').write(b)
