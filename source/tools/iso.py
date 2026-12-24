import sys,struct,os
src,out=sys.argv[1:3]
f=open(src,'rb')
def sec(n):
    f.seek(n*2352+24); return f.read(2048)
def rd(l,s): return b''.join(sec(l+i) for i in range((s+2047)//2048))[:s]
p=sec(16); print(p[8:72],p[40:72])
def walk(l,s,path):
    d=rd(l,s);o=0
    while o<len(d):
        n=d[o]
        if n==0:
            o=(o//2048+1)*2048; continue
        e=d[o:o+n]; lba=struct.unpack('<I',e[2:6])[0]; sz=struct.unpack('<I',e[10:14])[0]; nm=e[33:33+e[32]]
        o+=n
        if nm in(b'\0',b'\1'):continue
        nm=nm.decode('latin1').split(';')[0].replace('/','_')
        print(path+nm,lba,sz,'DIR' if e[25]&2 else '')
        if e[25]&2: walk(lba,sz,path+nm+'/')
        elif sz<8<<20:
            q=os.path.join(out,(path+nm).replace('/','__')); open(q,'wb').write(rd(lba,sz))
r=p[156:190]; walk(struct.unpack('<I',r[2:6])[0],struct.unpack('<I',r[10:14])[0],'')
