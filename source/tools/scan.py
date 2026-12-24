import struct,sys,collections
d=open('/home/user/dra/disc/SLUS_014.04','rb').read()[0x800:]
B=0x80010000
W=struct.unpack('<%dI'%(len(d)//4),d)
jt=collections.Counter()
for i,w in enumerate(W):
    if w>>26==3:
        t=0x80000000|((w&0x3ffffff)<<2)
        if B<=t<B+len(d): jt[t]+=1
# density of jr ra by 16KB
for k in range(0,len(W),4096):
    s=W[k:k+4096]
    print(hex(B+k*4),'jr ra',sum(w==0x03e00008 for w in s),'jal',sum(w>>26==3 for w in s),'gte',sum(w>>26==0x12 for w in s),'jr',sum((w&0xfc1fffff)==8 and w!=0x03e00008 for w in s),'zero',sum(w==0 for w in s),'targets',sum(B+k*4<=t<B+k*4+16384 for t in jt))
print(len(jt))
print('syscalls',[hex(B+i*4) for i,w in enumerate(W) if w==0xc])
