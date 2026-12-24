import struct,zlib,re,os
A=open('/home/user/dra/disc/A.VFS','rb').read()
t=open('/home/user/dra/disc/toc','rb').read()
N=1170;NB=N*12
def nm(o):return t[NB+o:t.index(b'\0',NB+o)].decode()
E=[struct.unpack('<III',t[i*12:i*12+12]) for i in range(N)]
files=[]
def walk(a,n,p):
    for i in range(a//12,a//12+n):
        x,y,z=E[i]
        s=nm(z&0xffffff)
        if s in('','.','..'):continue
        if z>>24==8:walk(x,y,p+s+'/')
        else:files.append((p+s,x,y,z>>24))
walk(0,E[0][1],'/')
def get(f):
    raw=A[(6+f[1])*2048:]
    if raw[:1]==b'\x78':
        try: return zlib.decompressobj().decompress(raw)
        except zlib.error: pass
    return raw[:f[2]]
if __name__=='__main__':
    print(len(files))
    ex={}
    for f in files:
        e=os.path.splitext(f[0])[1]; ex.setdefault(e,[0,0]); ex[e][0]+=1; ex[e][1]+=f[2]
    print(ex)
    for f in files:
        if f[0].endswith('.bin') or f[0].count('/')<2:
            d=get(f); print(f,A[(6+f[1])*2048:][:4].hex(),len(d)); 
            if f[0].startswith('/bin'): open('/home/user/dra/disc/bin/'+os.path.basename(f[0]),'wb').write(d)
