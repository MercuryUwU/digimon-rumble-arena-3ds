import sys,struct
from capstone import *
md=Cs(CS_ARCH_MIPS,CS_MODE_MIPS32+CS_MODE_LITTLE_ENDIAN);md.skipdata=True
def dis(path,base,a,b):
    d=open(path,'rb').read()
    if d[:8]==b'PS-X EXE':d=d[0x800:]
    for i in md.disasm(d[a-base:b-base],a): print('%08x %08x %s %s'%(i.address,struct.unpack('<I',i.bytes)[0],i.mnemonic,i.op_str))
if __name__=='__main__':
    a=int(sys.argv[1],16);b=int(sys.argv[2],16)
    p=sys.argv[3] if len(sys.argv)>3 else '/home/user/dra/disc/SLUS_014.04'
    dis(p,int(sys.argv[4],16) if len(sys.argv)>4 else 0x80010000,a,b)
