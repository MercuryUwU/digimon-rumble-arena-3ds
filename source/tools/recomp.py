#!/usr/bin/env python3
"""PS-X EXE + overlay static recompiler (MIPS R3000A -> C) for Digimon Rumble Arena."""
import struct,sys,os,bisect
ROOT=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT=os.path.join(ROOT,'port','gen')
class Mod:
    def __init__(s,name,base,data,slot,oid):
        s.name,s.base,s.data,s.slot,s.oid=name,base,data,slot,oid
        n=len(data)//4; s.W=struct.unpack('<%dI'%n,data[:n*4]); s.end=base+n*4
        s.starts=set(); s.extra=set(); s.lo=s.hi=None
    def has(s,a): return s.base<=a<s.end
    def w(s,a): return s.W[(a-s.base)>>2]
exe=open(ROOT+'/disc/SLUS_014.04','rb').read()[0x800:]
mods=[Mod('main',0x80010000,exe[:0x64000-0x10000],0,0)]
mods[0].text=(0x8001ae18,0x80060100)
for n,o in (('title',3),('game',5),('movie',6)): mods.append(Mod(n,0x800643c0,open(ROOT+'/disc/bin/%s.ovl'%n,'rb').read(),1,o))
for i in range(10): mods.append(Mod('st%02d'%i,0x800d3b00,open(ROOT+'/disc/bin/st%02d.ovl'%i,'rb').read(),2,7+i))
main=mods[0]; game=mods[2]
def sx(v): return v-0x10000 if v&0x8000 else v
def btarget(a,w): return a+4+(sx(w&0xffff)<<2)
def jtarget(a,w): return (a&0xf0000000)|((w&0x3ffffff)<<2)
JRRA=0x03e00008
def isbranch(w):
    op=w>>26
    return op in(1,4,5,6,7) or (op==0x12 and (w>>21&31)==8)
def valid(w):
    op=w>>26
    if op==0:
        f=w&63
        if f in(0,2,3): return (w>>21&31)==0
        if f in(4,6,7): return (w>>6&31)==0
        if f==8: return (w&0x1fffc0)==0
        if f==9: return (w&0x1f07c0)==0
        if f in(0xc,0xd,0x10,0x11,0x12,0x13,0x18,0x19,0x1a,0x1b): return True
        return 0x20<=f<=0x2b and f not in(0x28,0x29) and (w>>6&31)==0
    if op==1: return (w>>16&31) in(0,1,16,17)
    if op in(6,7): return (w>>16&31)==0
    if op==0xf: return (w>>21&31)==0
    if op==0x10: return True
    if op==0x12: return True
    return op in(2,3,4,5,8,9,10,11,12,13,14,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x28,0x29,0x2a,0x2b,0x2e,0x32,0x3a)
# ---- text range of overlays: find first/last long run bounded by jr ra
for m in mods[1:]:
    rets=[m.base+i*4 for i,w in enumerate(m.W) if w==JRRA]
    a=rets[0]
    while a-4>m.base and valid(m.w(a-4)) : a-=4
    # start at first real prologue or plausible insn
    p=a
    while p<rets[0] and m.w(p)==0: p+=4
    # move start forward to the first 'addiu sp,-N' within if junk precedes
    q=p
    while q<rets[0]:
        if m.w(q)>>16==0x27bd and m.w(q)&0x8000: break
        q+=4
    m.text=(q if q<rets[0] else p, rets[-1]+8)
_t=set()
for m in mods:
    for i,w in enumerate(m.W):
        if w>>26==3: _t.add((m.slot,jtarget(0x80000000,w)))
for m in mods[1:]:
    c=[t for sl,t in _t if sl==m.slot and m.base<=t<m.text[0]]
    for t in sorted(c):
        if all(valid(m.w(x)) for x in range(t,m.text[0],4)): print(m.name,'text lowered to %08x'%t); m.text=(t,m.text[1]); break
def find(a,frm):
    """module holding text address a as seen from module frm (None if dynamic)"""
    for m in ([frm,main]+([game] if frm.slot==2 else [])):
        if m.text[0]<=a<m.text[1]: return m
    return None
# function starts
CROSS=[]   # calls from the main program into an overlay slot: which overlay is meant is not known
for m in mods:
    a=m.text[0]
    while a<m.text[1]:
        w=m.w(a)
        if w>>26==3:
            t=jtarget(a,w); k=find(t,m)
            if k: k.starts.add(t)
            elif m.slot<2 and not any(x.has(t) for x in mods): pass
            # calls going up into overlays
            if not k:
                for x in mods:
                    # game's constructor switch at 8006e718 calls one address per stage, in stage order;
                    # adding all of them to every stage would split unrelated functions
                    if x.slot==2 and m is game: 
                        if x.oid-7==(a-0x8006e718)//0x18: assert x.has(t); x.starts.add(t)
                    elif x.slot>m.slot and x.text[0]<=t<x.text[1]: CROSS.append((x,t))
        a+=4
# pointers in data and lui/addiu pairs
def after_ret(m,t):
    p=t-4
    while p>m.text[0] and m.w(p)==0: p-=4
    if p<=m.text[0]: return True
    for q in (p,p-4):
        w=m.w(q)
        if w==JRRA: return True
    return False
for x,t in CROSS:   # a real start in one overlay, the middle of something in another
    if t in x.starts: continue
    if after_ret(x,t) or (x.w(t)>>16==0x27bd and x.w(t)&0x8000 and x.w(t-4)==0): x.starts.add(t)
    elif valid(x.w(t)): x.extra.add(t)
# jump tables: jr rX fed by lw from a constant table, bounded by a preceding sltiu
JT={}; bad_jt=[]
for m in mods:
    m.jtw=set()
    for a in range(m.text[0],m.text[1],4):
        w=m.w(a)
        if (w&0xfc1fffff)!=8 or w==JRRA: continue
        r=w>>21&31; lo=None; hi=None; n=None; need=None
        for b in range(a-4,max(m.text[0],a-0x60),-4):
            x=m.w(b); op=x>>26; xt=x>>16&31
            if lo is None and need is None and op==0x23 and xt==r: need=sx(x&0xffff); breg=x>>21&31; continue
            if need is not None and hi is None:
                if op==9 and lo is None and (x>>21&31)==xt and xt!=29: lo=sx(x&0xffff)
                elif op==0xf: hi=(x&0xffff)<<16
            if op==0xb and n is None: n=x&0xffff
            if hi is not None and n is not None: break
        ok=False
        if hi is not None and n and n<512:
            t=(hi+need+(lo or 0))&0xffffffff; k=next((q for q in (m,main) if q.base<=t<q.end),None)
            if k:
                ts=[k.w(t+4*i) for i in range(n)]
                if all(m.text[0]<=x<m.text[1] for x in ts): JT[(m.name,a)]=ts; ok=True; k.jtw.update(range(t,t+4*n,4)) if hasattr(k,'jtw') else None
        if not ok: bad_jt.append('%s %08x'%(m.name,a))
print('jump tables',len(JT),'unresolved',bad_jt)
ptrs=0
for m in mods:
    vis=[m,main]+([game] if m.slot==2 else [])
    cand=set()
    for i,w in enumerate(m.W):
        a=m.base+i*4
        if m.text[0]<=a<m.text[1]:
            if w>>26==0xf:
                r=w>>16&31;hi=(w&0xffff)<<16
                for j in range(1,14):
                    if a+j*4>=m.text[1]: break
                    x=m.w(a+j*4)
                    if x>>26==9 and (x>>21&31)==r: cand.add((hi+sx(x&0xffff))&0xffffffff)
                    if x>>26==0xf and (x>>16&31)==r: break
        elif w&3==0 and a not in m.jtw: cand.add(w)
    for t in cand:
        if t&3: continue
        for x in vis:
            if x.text[0]<=t<x.text[1] and t not in x.starts and after_ret(x,t) and valid(x.w(t)) and x.w(t)!=0:
                x.starts.add(t); ptrs+=1
            elif x.text[0]<=t<x.text[1] and t not in x.starts and valid(x.w(t)) and x.w(t)!=0: x.extra.add(t)
# manual entries
main.starts.add(0x8003dd50)
MANUAL_EXTRA=[int(l.split()[1],16) for l in open(ROOT+'/tools/entries.txt') if l.strip() and l.split()[0]=='main'] if os.path.exists(ROOT+'/tools/entries.txt') else []
for i,w in enumerate(main.W):   # return point of every setjmp call
    a=main.base+i*4
    if w==(3<<26|(0x8003fe1c&0xfffffff)>>2) and main.text[0]<=a<main.text[1]: main.extra.add(a+8)
main.extra.update(MANUAL_EXTRA)
for m in mods:
    for t in sorted(m.starts):
        if t>m.text[0] and not after_ret(m,t):
            pw=m.w(t-8); d=pw>>26 in(1,2,3,4,5,6,7) or pw>>26==0 and pw&63 in(8,9)
            print('start not after a return:',m.name,'%08x'%t,'prev',['%08x'%m.w(t-8+4*i) for i in range(3)],'DELAY' if (m.w(t-4)>>26 in(1,2,3,4,5,6,7) or m.w(t-4)>>26==0 and m.w(t-4)&63 in(8,9)) else '')
# ---- partition
def partition(m):
    lo,hi=m.text; S=sorted(m.starts|{lo}); m.funcs={}
    a=lo
    while a<hi:
        i=bisect.bisect_right(S,a); lim=S[i] if i<len(S) else hi
        p=a; far=a
        while p<lim:
            w=m.w(p)
            if isbranch(w):
                t=btarget(p,w)
                if a<=t<lim: far=max(far,t)
            elif w>>26==2:
                t=jtarget(p,w)
                if a<=t<lim: far=max(far,t)
            stop=(w==JRRA or w>>26==2 or (w>>26==4 and w>>16&0x3ff==0))
            if (w&0xfc1fffff)==8 and w!=JRRA:
                for t in JT.get((m.name,p),m.ptrw):
                    if a<=t<lim: far=max(far,t)
                stop=True
            p+=4
            if stop and p>far:
                p+=4; break
        p=min(p,lim)
        m.funcs[a]=p
        while p<hi and m.w(p)==0 and p not in m.starts: p+=4
        a=p
for m in mods: m.ptrw=sorted({w for i,w in enumerate(m.W) if m.text[0]<=w<m.text[1] and w&3==0 and not(m.text[0]<=m.base+i*4<m.text[1])})
for m in mods: partition(m)
def owner(m,a):
    k=sorted(m.funcs); i=bisect.bisect_right(k,a)-1
    return k[i] if i>=0 and a<m.funcs[k[i]] else None
# ---- codegen
RN=lambda n:'0' if n==0 else 'R(%d)'%n
warn=[]
def fname(m,a): return 'f_%s_%08x'%(m.name,a)
def ref(m,t):
    """C statement(s) calling address t from module m"""
    k=find(t,m)
    if k:
        if t not in k.funcs: k.extra.add(t)
        return '%s();'%fname(k,t)
    return 'psx_call(0x%08xu);'%t
def ins(m,a,w,L):
    op=w>>26;rs=w>>21&31;rt=w>>16&31;rd=w>>11&31;sa=w>>6&31;f=w&63;im=w&0xffff;s=sx(im)
    S,T=RN(rs),RN(rt)
    def set(r,e): return 'R(%d)=%s;'%(r,e) if r else ''
    if w==0: return ''
    if op==0:
        if f==0: return set(rd,'%s<<%d'%(T,sa) if sa else T)
        if f==2: return set(rd,'%s>>%d'%(T,sa))
        if f==3: return set(rd,'(u32)((s32)%s>>%d)'%(T,sa))
        if f==4: return set(rd,'%s<<(%s&31)'%(T,S))
        if f==6: return set(rd,'%s>>(%s&31)'%(T,S))
        if f==7: return set(rd,'(u32)((s32)%s>>(%s&31))'%(T,S))
        if f==0xc: return 'c->pc=0x%08xu;psx_syscall();'%a
        if f==0xd: return 'psx_break(0x%08xu,%d);'%(a,w>>6&0xfffff)
        if f==0x10: return set(rd,'c->hi')
        if f==0x11: return 'c->hi=%s;'%S
        if f==0x12: return set(rd,'c->lo')
        if f==0x13: return 'c->lo=%s;'%S
        if f==0x18: return '{s64 t=(s64)(s32)%s*(s32)%s;c->lo=(u32)t;c->hi=(u32)(t>>32);}'%(S,T)
        if f==0x19: return '{u64 t=(u64)%s*%s;c->lo=(u32)t;c->hi=(u32)(t>>32);}'%('(u32)'+S,'(u32)'+T)
        if f==0x1a: return 'DIV(%s,%s);'%(S,T)
        if f==0x1b: return 'DIVU(%s,%s);'%(S,T)
        if f in(0x20,0x21): return set(rd,S if rt==0 else T if rs==0 else '%s+%s'%(S,T))
        if f in(0x22,0x23): return set(rd,'(u32)%s-%s'%(S,T))
        if f==0x24: return set(rd,'%s&%s'%(S,T))
        if f==0x25: return set(rd,S if rt==0 else T if rs==0 else '%s|%s'%(S,T))
        if f==0x26: return set(rd,'%s^%s'%(S,T))
        if f==0x27: return set(rd,'~(%s|%s)'%(S,T) if rt or rs else '0xffffffffu')
        if f==0x2a: return set(rd,'(s32)%s<(s32)%s'%(S,T))
        if f==0x2b: return set(rd,'(u32)%s<(u32)%s'%(S,T))
    if op in(8,9): return set(rt,'%s+0x%xu'%(S,s&0xffffffff) if rs else '0x%xu'%(s&0xffffffff))
    if op==10: return set(rt,'(s32)%s<%d'%(S,s))
    if op==11: return set(rt,'(u32)%s<0x%xu'%(S,s&0xffffffff))
    if op==12: return set(rt,'%s&0x%xu'%(S,im))
    if op==13: return set(rt,'%s|0x%xu'%(S,im) if rs else '0x%xu'%im)
    if op==14: return set(rt,'%s^0x%xu'%(S,im))
    if op==15: return set(rt,'0x%xu'%(im<<16))
    if op>=0x20:
        ad='%s+0x%xu'%(S,s&0xffffffff) if s else S
        if rs==0: ad='0x%xu'%(s&0xffffffff)
        if op==0x20: return set(rt,'(u32)(s32)(s8)rd8(%s)'%ad)
        if op==0x21: return set(rt,'(u32)(s32)(s16)rd16(%s)'%ad)
        if op==0x23: return set(rt,'rd32(%s)'%ad)
        if op==0x24: return set(rt,'rd8(%s)'%ad)
        if op==0x25: return set(rt,'rd16(%s)'%ad)
        if op==0x22: return set(rt,'do_lwl(%s,%s)'%(ad,T))
        if op==0x26: return set(rt,'do_lwr(%s,%s)'%(ad,T))
        if op==0x28: return 'wr8(%s,%s);'%(ad,T)
        if op==0x29: return 'wr16(%s,%s);'%(ad,T)
        if op==0x2b: return 'wr32(%s,%s);'%(ad,T)
        if op==0x2a: return 'do_swl(%s,%s);'%(ad,T)
        if op==0x2e: return 'do_swr(%s,%s);'%(ad,T)
        if op==0x32: return 'gte_wd(%d,rd32(%s));'%(rt,ad)
        if op==0x3a: return 'wr32(%s,gte_rd(%d));'%(ad,rt)
    if op==0x10:
        if rs==0: return set(rt,'cop0_rd(%d)'%rd)
        if rs==4: return 'cop0_wr(%d,%s);'%(rd,T)
        if rs&16 and f==0x10: return 'cop0_rfe();'
    if op==0x12:
        if rs&16: return 'gte_cmd(0x%xu);'%(w&0x1ffffff)
        if rs==0: return set(rt,'gte_rd(%d)'%rd)
        if rs==2: return set(rt,'gte_rc(%d)'%rd)
        if rs==4: return 'gte_wd(%d,%s);'%(rd,T)
        if rs==6: return 'gte_wc(%d,%s);'%(rd,T)
    return 'psx_badop(0x%08xu,0x%08xu);'%(a,w)
def reads(w):
    op=w>>26;rs=w>>21&31;rt=w>>16&31;f=w&63
    if w==0: return ()
    if op==0:
        if f in(0,2,3): return(rt,)
        if f in(8,9,0x11,0x13): return(rs,)
        if f in(0x10,0x12,0xc,0xd): return()
        return(rs,rt)
    if op in(2,3,15): return()
    if op in(1,6,7): return(rs,)
    if op in(4,5): return(rs,rt)
    if op==0x10 or op==0x12: return(rt,) if rs in(4,6) else()
    if op in(0x22,0x26): return(rs,)   # lwl/lwr merge in-flight rt: no hazard
    if op in(0x28,0x29,0x2a,0x2b,0x2e): return(rs,rt)
    return(rs,)
def loadreg(w):
    op=w>>26
    if op in(0x20,0x21,0x22,0x23,0x24,0x25,0x26): return w>>16&31
    if op in(0x10,0x12) and (w>>21&31) in(0,2): return w>>16&31
    return 0
# functions the port wraps by hand (port/src/quick.c): the translated body gets the ending _orig
WRAP={('game',0x8007f5d8),('game',0x80070300)}
def emit(m,a0,a1,entry,out):
    labels=set()
    jr=False
    for a in range(a0,a1,4):
        w=m.w(a)
        if isbranch(w):
            t=btarget(a,w)
            if a0<=t<a1: labels.add(t)
        elif w>>26==2:
            t=jtarget(a,w)
            if a0<=t<a1: labels.add(t)
        elif (w&0xfc1fffff)==8 and w!=JRRA:
            if (m.name,a) in JT: labels.update(t for t in JT[(m.name,a)] if a0<=t<a1)
            else: jr=True
    jl0=[t for t in m.ptrw if a0<=t<a1] if jr else []; jl=jl0
    labels|=set(jl)
    if entry!=a0: labels.add(entry)
    o=out.append
    o('void %s(void){CPU;'%(fname(m,entry)+('_orig' if (m.name,entry) in WRAP else '')))
    if entry!=a0: o('goto L%08x;'%entry)
    def goto(frm,t):
        if a0<=t<a1:
            return ('CHECK(0x%08xu);goto L%08x;'%(t,t)) if t<=frm else 'goto L%08x;'%t
        return ref(m,t)+'return;'
    o('ENTER(0x%08xu);'%entry)
    a=a0;cyc=0
    # block cycle costs
    def flush():
        nonlocal cyc
        if cyc: o('CYC(%d);'%cyc); cyc=0
    ended=False
    while a<a1:
        w=m.w(a)
        if a in labels: flush(); o('L%08x:;'%a)
        ended=False
        cyc+=1
        op=w>>26
        if isbranch(w) or op in(2,3) or (op==0 and (w&63) in(8,9)):
            ds=m.w(a+4) if m.has(a+4) else 0
            if isbranch(ds) or ds>>26 in(2,3) or (ds>>26==0 and (ds&63) in(8,9)):
                warn.append('%s branch in delay slot %08x'%(m.name,a)); ds=0
            cyc+=1
            rs=w>>21&31;rt=w>>16&31
            d=ins(m,a+4,ds,labels)
            if a+4 in labels and a+4<a1: pass
            nxt=a+8
            if isbranch(w):
                if op==4: cond='%s==%s'%(RN(rs),RN(rt)) if rs!=rt else '1'
                elif op==5: cond='%s!=%s'%(RN(rs),RN(rt))
                elif op==6: cond='(s32)%s<=0'%RN(rs)
                elif op==7: cond='(s32)%s>0'%RN(rs)
                elif op==1: cond='(s32)%s%s0'%(RN(rs),'>=' if rt&1 else '<')
                else: cond='gte_cond()==%d'%(rt&1); 
                flush()
                link='R(31)=0x%08xu;'%nxt if op==1 and rt&16 else ''
                t=btarget(a,w)
                if cond=='1':
                    o(link+d+goto(a,t)); ended=True
                elif link: o('{int b=%s;%s%sif(b){%s}}'%(cond,link,d,ref(m,t)))
                else:
                    wr=dest(ds)
                    if d and wr and wr in(rs,rt): o('{int b=%s;%sif(b){%s}}'%(cond,d,goto(a,t)))
                    elif d: o('%sif(%s){%s}'%(d,cond,goto(a,t))) if not sidefx(ds,rs,rt) else o('{int b=%s;%sif(b){%s}}'%(cond,d,goto(a,t)))
                    else: o('if(%s){%s}'%(cond,goto(a,t)))
            elif op==2: flush(); o(d+goto(a,jtarget(a,w))); ended=True
            elif op==3:
                flush(); o('R(31)=0x%08xu;%s%s'%(nxt,d,ref(m,jtarget(a,w))))
            elif w==JRRA: flush(); o(d+'return;'); ended=True
            elif (w&63)==8:
                flush()
                jt=JT.get((m.name,a)); jl=sorted(set(jt)) if jt else jl0
                if jl and rs!=31:
                    o('{u32 t=%s;%sswitch(t){'%(RN(rs),d)+''.join('case 0x%08xu:%s'%(t,'goto L%08x;'%t if a0<=t<a1 else ref(m,t)+'return;') for t in jl)+'default:psx_call(t);return;}}')
                else: o('{u32 t=%s;%spsx_call(t);return;}'%(RN(rs),d))
                ended=True
            else:
                flush(); rd=w>>11&31
                o('{u32 t=%s;R(%d)=0x%08xu;%spsx_call(t);}'%(RN(rs),rd,nxt,d))
            # delay slot itself a label -> must still exist as an instruction
            if a+4 in labels:
                if not ended: o('goto L%08x;'%(a+8) if a+8<a1 else 'return;'); labels.add(a+8)
                a+=4
            else: a+=8
            continue
        # load delay hazard
        lr=loadreg(w)
        if lr and a+4<a1 and a+4 not in labels:
            n=m.w(a+4)
            nb=isbranch(n) or n>>26 in(2,3) or (n>>26==0 and (n&63) in(8,9))
            if lr in reads(n):
                warn.append('%s load hazard %08x'%(m.name,a))
                if not nb and dest(n)!=lr:
                    s=ins(m,a,w,labels); o('{u32 old=R(%d);%su32 nw=R(%d);R(%d)=old;%sR(%d)=nw;}'%(lr,s,lr,lr,ins(m,a+4,n,labels),lr)); a+=8;cyc+=1;continue
        s=ins(m,a,w,labels)
        if s: o(s)
        a+=4
    flush()
    if not ended: o(ref(m,a1) if m.text[0]<=a1<m.text[1] else 'psx_badop(0x%08xu,0);'%a1)
    o('}')
def dest(w):
    op=w>>26
    if w==0: return 0
    if op==0: return 0 if (w&63) in(8,0xc,0xd,0x11,0x13,0x18,0x19,0x1a,0x1b) else w>>11&31
    if 8<=op<=15 or 0x20<=op<=0x26: return w>>16&31
    if op in(0x10,0x12) and (w>>21&31) in(0,2): return w>>16&31
    return 0
def sidefx(w,rs,rt): return False
for m in mods: m.done={}
# iterate until extra entries settle
changed=True
while changed:
    changed=False
    for m in mods:
        for a in sorted(set(m.funcs)|m.extra):
            if a in m.done: continue
            changed=True
            if a in m.funcs: a0=a
            else:
                a0=owner(m,a)
                if a0 is None: 
                    # padding nops before a function: fall to next
                    k=min(x for x in m.funcs if x>a) if any(x>a for x in m.funcs) else None
                    m.done[a]='void %s(void){%s}'%(fname(m,a),fname(m,k)+'();' if k else ''); continue
            out=[]; emit(m,a0,m.funcs[a0],a,out); m.done[a]='\n'.join(out)
os.makedirs(OUT,exist_ok=True)
for f in os.listdir(OUT): os.remove(os.path.join(OUT,f))
h=open(OUT+'/funcs.h','w')
for m in mods:
    for a in m.done: h.write('void %s(void);\n'%fname(m,a))
    for n,a in sorted(WRAP):
        if n==m.name: assert a in m.done; h.write('void %s_orig(void);\n'%fname(m,a))
h.close()
nf=0
for m in mods:
    ks=sorted(m.done); C=150
    for i in range(0,len(ks),C):
        with open(OUT+'/%s_%02d.c'%(m.name,i//C),'w') as g:
            g.write('#include "recomp.h"\n#include "funcs.h"\n')
            for k in ks[i:i+C]: g.write(m.done[k]+'\n')
    nf+=len(ks)
with open(OUT+'/tables.c','w') as g:
    g.write('#include "recomp.h"\n#include "funcs.h"\n')
    for m in mods:
        ks=sorted(m.done); g.write('static const FnEnt e_%s[]={'%m.name+','.join('{0x%08xu,%s}'%(k,fname(m,k)) for k in ks)+'};\n')
    g.write('const FnMod fn_mods[]={'+','.join('{"%s",%d,%d,0x%08xu,0x%08xu,e_%s,%d}'%(m.name,m.slot,m.oid,m.text[0],m.text[1],m.name,len(m.done)) for m in mods)+'};\nconst int fn_mods_n=%d;\n'%len(mods))
for m in mods: print(m.name,'text %08x-%08x'%m.text,'funcs',len(m.funcs),'extra',[hex(x) for x in sorted(m.extra-set(m.funcs))][:20])
print(nf,'functions',ptrs,'pointer starts'); print('\n'.join(warn))
