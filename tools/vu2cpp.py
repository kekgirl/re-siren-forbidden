# vu2cpp.py <file with VU1 code at offset> <offset> <out dir>: translates the VU1 program to siren_vu1_code.inl / _words.inl
import struct,sys
c=open(sys.argv[1],'rb').read()[int(sys.argv[2]):][:0x4000]; out=sys.argv[3]
P=[struct.unpack_from('<II',c,i*8) for i in range(2048)]
N=max(i for i,p in enumerate(P) if p!=(0,0))+1
s16=lambda v,b:(v&(1<<b)-1)-((v>>b-1&1)<<b)
rev=lambda d:(d>>3&1)|(d>>1&2)|(d<<1&4)|(d<<3&8)   # VU dest (x=8) -> SSE mask (x=1)
class X: pass
def dec(n):
    lo,up=P[n]; o=X(); o.n=n; o.vr=[]; o.vir=[]; o.vw=None; o.uw=None; o.viw=None; o.pre=[]; o.U=[]; o.L=[]; o.br=None; o.delay=False; o.fmac=False; o.ur=None; o.mr=o.sr=o.ss=False; o.e=up>>30&1
    D=up>>21&15; M=rev(D); ft=up>>16&31; fs=up>>11&31; fd=up>>6&31; op=up&63
    sp=(up&3)|(up>>4&0x7c) if op>=60 else None
    def rd(r,m):
        if r and m: o.vr.append((r,m))
    A=f'norm(vf[{fs}])'; k=op if sp is None else sp; acc=sp is not None
    T=lambda l:f'splat<{l}>(norm(vf[{ft}]))'; full=f'norm(vf[{ft}])'
    kind=None
    if k<=0x1b and (sp is None or k<0x10 or k>=0x18):
        kind={0:'add',1:'sub',2:'madd',3:'msub',4:'max',5:'min',6:'mul'}[k>>2]; B=T(k&3); bl=1<<(k&3)
    elif k in(0x1c,0x20,0x21,0x24,0x25): kind={0x1c:'mul',0x20:'add',0x21:'madd',0x24:'sub',0x25:'msub'}[k]; B='getQ(c, now)'; bl=0
    elif k in(0x1e,0x22,0x23,0x26,0x27) or(sp is None and k in(0x1d,0x1f)): kind={0x1e:'mul',0x22:'add',0x23:'madd',0x26:'sub',0x27:'msub',0x1d:'max',0x1f:'min'}[k]; B='_mm_set1_ps(c.i)'; bl=0
    elif 0x28<=k<=0x2f and k not in(0x2e,) and not(acc and k in(0x2b,0x2f)): kind={0x28:'add',0x29:'madd',0x2a:'mul',0x2b:'max',0x2c:'sub',0x2d:'msub',0x2f:'min'}[k]; B=full; bl=M
    if kind:
        rd(fs,M); rd(ft,bl)
        if kind in('max','min'): A=A.replace('norm','normz'); B=B.replace('norm','normz'); e=f'_mm_{kind}_ps({A}, {B})'
        elif kind in('add','sub','mul'): e=f'_mm_{kind}_ps({A}, {B})'
        else: e=f'_mm_{kind[1:]}_ps(c.acc, _mm_mul_ps({A}, {B}))'
        o.fmac=kind not in('max','min')
    elif k==0x2e:
        sh=lambda r,a:f'_mm_shuffle_ps(norm(vf[{r}]), norm(vf[{r}]), {a})'
        m=f'_mm_mul_ps({sh(fs,"0xC9")}, {sh(ft,"0xD2")})'; e=f'_mm_blend_ps({m if acc else f"_mm_sub_ps(c.acc, {m})"}, _mm_setzero_ps(), 8)'; o.fmac=True; rd(fs,7); rd(ft,7)
    elif acc and 0x10<=k<=0x13: e=f'_mm_mul_ps(itof(vf[{fs}]), _mm_set1_ps({["1.0f","0.0625f","1.0f / 4096.0f","1.0f / 32768.0f"][k&3]}))'; rd(fs,M); fd=ft; acc=False
    elif acc and 0x14<=k<=0x17: e=f'ftoi(vf[{fs}], {["1.0f","16.0f","4096.0f","32768.0f"][k&3]})'; rd(fs,M); fd=ft; acc=False
    elif acc and k==0x1d: e=f'_mm_and_ps(normz(vf[{fs}]), ints(0x7FFFFFFFu))'; rd(fs,M); fd=ft; acc=False
    elif acc and k==0x1f: e=None; rd(fs,7); rd(ft,8); o.U=[f'clip(c, vf[{fs}], vf[{ft}], now);']
    elif acc and k in(0x2f,0x30): e=None
    else: raise SystemExit(f'upper {n*8:x} {up:08x}')
    if e:
        o.ur=(e,M,D,acc)
        if not acc and fd: o.uw=(fd,M)
    if up>>31: o.L=[f'c.i = normf(_mm_cvtss_f32(_mm_castsi128_ps(_mm_cvtsi32_si128(int(0x{lo:08x}u)))));']; return o
    if lo in(0,0x8000033c): return o
    h=lo>>25; D=lo>>21&15; M=rev(D); t=lo>>16&31; s=lo>>11&31; d=lo>>6&31; it,is_,id_=t&15,s&15,d&15; imm=s16(lo,11); i15=(lo&0x7ff)|(lo>>10&0x7800)
    comp=0 if D&8 else 1 if D&4 else 2 if D&2 else 3
    def vr(r):
        if r: o.vir.append(r)
        return f'vi[{r}]'
    def vw(r,e,lat=1,delay=False):
        if r: o.viw=(r,lat); o.delay=delay; o.L.append(f'vi[{r}] = int16_t({e});')
    def fw(r,e):
        if r: o.vw=(r,M); o.L.append(('W',r,M,e))
    tgt=n+1+imm
    if h==0: a=vr(is_); fw(t,f'_mm_loadu_ps(at(c, {a} + {imm}))')
    elif h==1: a=vr(it); rd(s,M); o.L=[f'store<{M}>(c, {a} + {imm}, vf[{s}], now);']
    elif h==4: a=vr(is_); vw(it,f'loadInt<{comp}>(c, {a} + {imm})',4)
    elif h==5: a=vr(is_); b=vr(it); o.L=[f'store<{M}>(c, {a} + {imm}, ints({b} & 0xFFFF), now);']
    elif h in(8,9): vw(it,f'{vr(is_)} {"+-"[h&1]} {i15}',1,True)
    elif h==0x12: vw(1,f'(readClip(c, now) & 0x{lo&0xffffff:x}u) != 0u')
    elif h==0x1c: vw(it,'readClip(c, now) & 0xFFFu')
    elif h==0x15: o.ss=True; o.L=[f'setSticky(c, 0x{((lo>>21&1)<<11|lo&0x7ff)&0xfc0:x}u, now);']
    elif h==0x16: m=(lo>>21&1)<<11|lo&0x7ff; assert not m&0xc3f&~0xc0; o.sr=True; vw(it,f'readSticky(c, now) & 0x{m:x}u')
    elif h==0x1a: o.mr=True; vw(it,f'readMac(c, now) & uint32_t({vr(is_)} & 0xFFFF)')
    elif h==0x20: o.br=('B',tgt,None,[])
    elif h==0x21: vw(it,f'{n+2}'); o.br=('B',tgt,n+2,[])
    elif h==0x24: vr(is_); o.br=('J',None,None,[is_])
    elif h in(0x28,0x29): vr(is_); vr(it); o.br=('C',tgt,'{0} %s {1}'%('==' if h==0x28 else '!='),[is_,it])
    elif h in(0x2c,0x2d,0x2e,0x2f): vr(is_); o.br=('C',tgt,'{0} %s 0'%{0x2c:'<',0x2d:'>',0x2e:'<=',0x2f:'>='}[h],[is_])
    elif h==0x40:
        f=lo&63; q=(lo&3)|(lo>>4&0x7c); sf=lo>>21&3; tf=lo>>23&3
        if f in(0x30,0x31,0x34,0x35): a=vr(is_); b=vr(it); vw(id_,f'{a} {({0x30:"+",0x31:"-",0x34:"&",0x35:"|"})[f]} {b}',1,True)
        elif f==0x32: vw(it,f'{vr(is_)} + {s16(lo>>6,5)}',1,True)
        elif f<60: raise SystemExit(f'lower {n*8:x} {lo:08x}')
        elif q==0x30: rd(s,M); fw(t,f'vf[{s}]')
        elif q==0x31: rd(s,15); fw(t,f'_mm_shuffle_ps(vf[{s}], vf[{s}], 0x39)')
        elif q==0x34: a=vr(is_); fw(t,f'_mm_loadu_ps(at(c, {a}))'); vw(is_,f'{a} + 1',1,True)
        elif q==0x35: a=vr(it); rd(s,M); o.L=[f'store<{M}>(c, {a}, vf[{s}], now);']; vw(it,f'{a} + 1',1,True)
        elif q==0x37: a=vr(it); rd(s,M); vw(it,f'{a} - 1',1,True); o.L.append(f'store<{M}>(c, {a}, vf[{s}], now);')
        elif q==0x38: rd(s,1<<sf); rd(t,1<<tf); o.pre=['waitQ(c, now);']; o.L=[f'setQ(c, div(lane<{sf}>(vf[{s}]), lane<{tf}>(vf[{t}])), now + 7u, now);']
        elif q==0x39: rd(t,1<<tf); o.pre=['waitQ(c, now);']; o.L=[f'setQ(c, root(normf(lane<{tf}>(vf[{t}]))), now + 7u, now);']
        elif q==0x3a: rd(s,1<<sf); rd(t,1<<tf); o.pre=['waitQ(c, now);']; o.L=[f'setQ(c, rsqrt(lane<{sf}>(vf[{s}]), lane<{tf}>(vf[{t}])), now + 13u, now);']
        elif q==0x3b: o.pre=['waitQ(c, now);']
        elif q==0x3c: rd(s,1<<sf); vw(it,f'_mm_extract_epi32(_mm_castps_si128(vf[{s}]), {sf})',1,True)
        elif q==0x3d: fw(t,f'ints(uint32_t({vr(is_)}))')
        elif q==0x64: fw(t,'_mm_set1_ps(getP(c, now))')
        elif q==0x68: vw(it,'int32_t(top)')
        elif q==0x69: vw(it,'int32_t(itop)')
        elif q==0x6c: a=vr(is_); o.pre=['waitKick(c, now);']; o.L=[f'startKick(c, {a}, now);']
        elif q in(0x70,0x71,0x72,0x73):
            rd(s,7); o.pre=['if (c.efuFree > now) now = c.efuFree;']; g=f'dot3(vf[{s}])'
            o.L=['setP(c, %s, %du, now);'%({0x70:g,0x71:f'inv({g})',0x72:f'root({g})',0x73:f'inv(root({g}))'}[q],{0x70:11,0x71:18,0x72:18,0x73:24}[q])]
        elif q in(0x78,0x79,0x7a):
            rd(s,1<<sf); o.pre=['if (c.efuFree > now) now = c.efuFree;']; g=f'normf(lane<{sf}>(vf[{s}]))'
            o.L=['{ const float v = %s; setP(c, %s, %du, now); }'%((g,)+{0x78:('v >= 0.0f ? root(v) : v',12),0x79:('v >= 0.0f ? inv(root(v)) : v',18),0x7a:('inv(v)',12)}[q])]
        elif q==0x7b: o.pre=['waitP(c, now);']
        else: raise SystemExit(f'lower {n*8:x} {lo:08x}')
    else: raise SystemExit(f'lower {n*8:x} {lo:08x}')
    return o
O=[dec(n) for n in range(N)]
# --- control flow ---
entries=set(n for n in range(0,18) if n<N)|{n+2 for n in range(N) if O[n].e}
rets={o.br[2] for o in O if o.br and o.br[0]=='B' and o.br[2]}
lead=set(entries)|rets|set(range(0x2718//8,0x2b98//8))|{0}  # that range is reached through a jump table in VU1 data
for o in O:
    if o.br:
        assert not O[o.n+1].br or o.n+1>=N, hex(o.n*8)
        if o.br[1] is not None: lead.add(o.br[1])
        lead.add(o.n+2)
lead={l for l in lead if l<N}
pred={n:set() for n in range(N)}
jr=[o.n+1 for o in O if o.br and o.br[0]=='J']; ends=[o.n+1 for o in O if o.e]
slot={o.n+1:o for o in O if o.br}
for n in range(N):
    if n+1<N and not(n in slot and slot[n].br[0] in 'BJ') and n not in ends: pred[n+1].add(n)
    if n in slot and slot[n].br[1] is not None: pred[slot[n].br[1]].add(n)
for r in rets:  pred[r]|=set(jr)
for e in entries: pred[e]|=set(ends)
def mark(readers,stop):
    seen=set(); need=set(); st=[(p,1) for r in readers for p in pred[r]]
    while st:
        n,d=st.pop()
        if (n,d) in seen: continue
        seen.add((n,d))
        if O[n].fmac: need.add(n)
        if stop(O[n]) and d>=4: continue
        st+=[(p,min(d+1,4)) for p in pred[n]]
    return need
need=mark([o.n for o in O if o.mr],lambda o:o.fmac)|mark([o.n for o in O if o.sr],lambda o:o.ss)
# --- output ---
w=[]; e=w.append; LAT=4
def pair(o,k,hist,rem,first,wrb):
    """k: pairs since block start; hist: [(index,reg,mask,latency,'f'|'i')] ; rem: pairs left in the block after this one"""
    ln=[]
    for r,m in o.vr:
        if k<LAT: q=m
        else:
            q=0
            for j,rr,mm,_,t in hist:
                if t=='f' and rr==r and k-j<LAT: q|=m&mm
        if q: ln.append(f'wait<{q}>(c, {r}, now);')
    for r in dict.fromkeys(o.vir):
        last=[h for h in hist if h[4]=='i' and h[1]==r]
        if last and (last[-1][3]==1 or k-last[-1][0]>=LAT): continue
        if last or k<LAT: ln.append(f'if (c.viReady[{r}] > now) now = c.viReady[{r}];')
    ln+=o.pre
    if o.ur:
        ex,m,d,acc=o.ur; ln.append(f'const V u = {ex};')
    ln+=o.U
    if o.br and o.br[0]!='B':
        def rv(r):
            if first: return f'(bvr == {r} ? bv : vi[{r}])'
            if wrb and wrb[0]==r: return 'bv'
            return f'vi[{r}]'
        if o.br[0]=='C': ln.append('br = '+o.br[2].format(*[f'int16_t({rv(r)})' if r else '0' for r in o.br[3]])+';')
        else: ln.append(f'jt = {rv(o.br[3][0])};')
    if o.ur and o.n in need: ln.append(f'fmacFlags<{o.ur[2]}>(c, u, now);')
    if o.delay: ln.append(f'bv = vi[{o.viw[0]}];')
    for l in o.L:
        if isinstance(l,tuple):
            if not(o.uw and o.uw[0]==l[1]): ln.append(f'put<{l[2]}>(vf[{l[1]}], {l[3]});')
        else: ln.append(l)
    if o.ur and (o.ur[3] or o.uw): ln.append(f'put<{o.ur[1]}>({"c.acc" if o.ur[3] else f"vf[{o.uw[0]}]"}, u);')
    if o.vw and not(o.uw and o.uw[0]==o.vw[0]): ln.append(f'busy<{o.vw[1]}>(c, {o.vw[0]}, now + 4u);'); hist.append((k,*o.vw,4,'f'))
    if o.uw: ln.append(f'busy<{o.uw[1]}>(c, {o.uw[0]}, now + 4u);'); hist.append((k,*o.uw,4,'f'))
    if o.viw:
        if o.viw[1]==4: ln.append(f'c.viReady[{o.viw[0]}] = now + 4u;')
        elif rem<LAT or True: ln.append(f'c.viReady[{o.viw[0]}] = 0;')
        hist.append((k,o.viw[0],0,o.viw[1],'i'))
    ln.append('++now;')
    e(f'    {{ /* {o.n*8:x} */ '+' '.join(ln)+' }')
def goto(t,frm):
    if t>=N: return f'{{ pc = {t*8}u; return false; }}'
    return (f'{{ if (now > limit) {{ pc = {t*8}u; return false; }} goto L{t*8:x}; }}' if t<=frm else f'goto L{t*8:x};')
e('dispatch:'); e('    switch (pc) {')
for l in sorted(lead): e(f'    case 0x{l*8:x}u: goto L{l*8:x};')
e('    default: return false; }')
for l in sorted(lead):
    e(f'L{l*8:x}:')
    n=l; k=0; hist=[]; prev=None
    seq=[]
    while True:
        seq.append(n)
        if O[n].br or O[n].e:
            if n+1<N: seq.append(n+1)
            break
        if n+1>=N or n+1 in lead: break
        n+=1
    for k,n in enumerate(seq):
        o=O[n]; pair(o,k,hist,len(seq)-1-k,k==0,(prev.viw if prev and prev.delay else None)); prev=o
    e(f'    bvr = {prev.viw[0] if prev.delay else 0};')
    last=O[seq[-2]] if len(seq)>1 else None; h=seq[-1]
    if last and last.e:
        if last.br: raise SystemExit('E bit on a branch')
        t=slot[h].br if h in slot else None
        e(f'    pc = {(h+1)*8}u; return true;')
    elif last and last.br:
        ty,t,_,_=last.br
        if ty=='B': e('    '+goto(t,h))
        elif ty=='C': e(f'    if (br) {goto(t,h)}'); e('    '+goto(h+1,h))
        else: e('    pc = uint32_t(jt & 0x7FF) * 8u; if (now > limit) return false; goto dispatch;')
    else: e('    '+goto(h+1,h))
open(out+'/siren_vu1_code.inl','w').write('\n'.join(w)+'\n')
bits=[0]*((N+31)//32)
for l in lead: bits[l//32]|=1<<l%32
words=[x for p in P[:N] for x in p]
open(out+'/siren_vu1_words.inl','w').write('static const uint32_t kWords[] = {'+','.join(f'0x{x:x}u' for x in words)+'};\nstatic const uint32_t kEntry[] = {'+','.join(f'0x{x:x}u' for x in bits)+'};\n')
print(N,'pairs',len(lead),'blocks',len(need),'flag producers')
