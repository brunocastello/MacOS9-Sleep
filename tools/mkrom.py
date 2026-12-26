"""mkrom.py OUT.bin NEW_ROM ORIG NAME : MacBinary from a tbxi output (+ .rdump/.idump), checked against the original."""
import sys,struct,binascii
from macresources import parse_rez_code, parse_file, make_file
out,new,orig,name=sys.argv[1:5]
d=open(new,'rb').read(); od=open(orig,'rb').read()
R=list(parse_rez_code(open(new+'.rdump','rb').read()))
O={(x.type,x.id):x for x in parse_file(open(orig+'/..namedfork/rsrc','rb').read())}
N={(x.type,x.id):x for x in R}
assert N.keys()==O.keys(),(len(N),len(O))
for k in O:
    assert O[k].attribs==N[k].attribs and O[k].name==N[k].name,k
    a,b=bytes(O[k].data),bytes(N[k].data)
    if a!=b: print('changed resource',k,len(a),len(b),'words',[(hex(i),a[i:i+4].hex(),b[i:i+4].hex()) for i in range(0,len(a),4) if a[i:i+4]!=b[i:i+4]])
# each cfrg fragment in the data fork must start with a PEF header, as in the original
c=bytes(N[(b'cfrg',28)].data) if (b'cfrg',28) in N else b''
co=bytes(O[(b'cfrg',28)].data) if c else b''
def frs(c):
    n,=struct.unpack('>H',c[30:32]); p=32; r=[]
    for _ in range(n):
        where=c[p+23]; o,l=struct.unpack('>II',c[p+24:p+32]); sz,=struct.unpack('>H',c[p+40:p+42]); nm=c[p+43:p+43+c[p+42]]; r.append((nm,where,o,l)); p+=sz
    return r
if c:
    for (n1,w1,o1,l1),(n2,w2,o2,l2) in zip(frs(co),frs(c)):
        ok=(od[o1:o1+l1]==d[o2:o2+l2]) if l1 else None
        print(n1,w1,hex(o1),'->',hex(o2),l1,'same bytes',ok)
        assert ok is not False
r=make_file(R); h=bytearray(128); nm=name.encode('mac_roman'); h[1]=len(nm); h[2:2+len(nm)]=nm; h[65:73]=b'tbxichrp'
struct.pack_into('>II',h,83,len(d),len(r)); h[122]=h[123]=129; struct.pack_into('>H',h,124,binascii.crc_hqx(bytes(h[:124]),0))
pad=lambda b:bytes(b)+bytes(-len(b)%128)
open(out,'wb').write(bytes(h)+pad(d)+pad(r)); print('wrote',out,len(d),len(r))
