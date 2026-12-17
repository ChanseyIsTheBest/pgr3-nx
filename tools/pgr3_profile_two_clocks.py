# pgr3_profile_two_clocks.py RUN_A ELF_A RUN_B ELF_B [THREAD] [--top=N] [--map NRO_OF_ELF_B NRO_RUN_B]: a thread's functions in two
# console runs of one scene at two processor clocks and one memory clock (the user's overclock on and off): ms a frame in each, and
# the part that does not follow the processor's clock (time = C / clock + M: waiting for memory, a line coming over from another
# core, anything of a fixed time), with one standard error from the sample counts; then by kind of code and by family.
# The ELF must be the run's own build (a neighbour's symbols are off by the bytes the build moved: --map finds the shift from the
# two NROs when a build's ELF was not kept). Paths are this PC's, as in the other pgr3_profile_* tools.
import sys,re,bisect,collections,subprocess,glob,statistics as st
args=[a for a in sys.argv[1:] if not a.startswith('--')]; runA,elfA,runB,elfB=args[:4]; thread=args[4] if len(args)>4 else 'Main XThread'
NM=r'C:\devkitPro\devkitA64\bin\aarch64-none-elf-nm.exe'; ROOT='D:/projectgothamracing3/pgr3-nx/'
def syms(elf):
    A=[];N=[]
    for l in subprocess.run([NM,'-n','-C','--defined-only',elf],capture_output=True,text=True,errors='replace').stdout.splitlines():
        p=l.split(' ',2)
        if len(p)==3 and p[1] in 'tTwW': A.append(int(p[0],16)); N.append(p[2])
    return A,N
hand=set(re.findall(r'(?m)^([0-9A-F]{8})\b',open('D:/projectgothamracing3/merge/app/src/cpu/hot/hand.txt').read()))
def kind(n):
    m=re.search(r'sub_([0-9A-F]{8})',n)
    if n.startswith('banjo::hand::') or 'banjo::hand::' in n[:60] or (m and m.group(1) in hand and ('sub_' in n[:40] or 'banjo::hot::' in n[:40])): return 'hand native'
    if 'banjo::hot::' in n[:40] or re.match(r'(__imp__)?sub_[0-9A-F]{8}$',n): return 'machine'
    return 'native'
def short(n):
    n=n.replace('(anonymous namespace)','{anon}'); d=0; out=''
    for ch in n:
        if ch=='(' and d==0: break
        d+=ch=='<'; d-=ch=='>'; out+=ch
    return out[:78]
def delta_map(nro_elf,nro_run):
    a=open(nro_elf,'rb').read(); b=open(nro_run,'rb').read(); M=[]
    for p in range(0x1000,min(len(a),0x2e00000),0x400):
        d=None
        for off in range(0,0x400,16):
            w=a[p+off:p+off+32]
            if len(set(w))<12: continue
            q=b.find(w,max(0,p+off-0x800),p+off+0x800)
            if q>=0 and b.find(w,q+4,p+off+0x800)<0 and (q-p-off)%4==0: d=q-(p+off); break
        M.append(d)
    # fill and smooth: the mode of the nine around
    out=[]
    for i in range(len(M)):
        w=[x for x in M[max(0,i-4):i+5] if x is not None]
        out.append(collections.Counter(w).most_common(1)[0][0] if w else (out[-1] if out else 0))
    return out
def prof(run,last,mapd=None):
    P=ROOT+'out/console_runs/%s/rex/rex_profile.log'%run; reps=[];cur=None;th=None
    for l in open(P,encoding='utf-8',errors='replace'):
        m=re.match(r'==== [\d.]+ s \| mode: \w+ \| game ([\d.]+) fps \| CPU total (\d+)%',l)
        if m: cur=dict(fps=float(m[1]),total=int(m[2]),t={},clk=None); reps.append(cur); th=None; continue
        if cur is None: continue
        m=re.match(r'-- thread \d+ "([^"]*?)(#[^"]*)?": CPU ([\d.]+)%',l)
        if m:
            tn=re.sub(r' \((F8|F).*$','',m[1]); th=cur['t'].setdefault(tn,dict(cpu=0.0,pcs=collections.Counter())); th['cpu']+=float(m[3]); continue
        if l.startswith('-- '): th=None; continue
        m=re.match(r'\s+[\d.]+%\s+pc image\+0x([0-9a-f]+) x(\d+)',l)
        if m and th is not None: th['pcs'][int(m[1],16)]+=int(m[2])
        m=re.search(r'clocks: CPU ([\d.]+) MHz, GPU ([\d.]+) MHz, memory ([\d.]+) MHz',l)
        if m and cur['clk'] is None: cur['clk']=(float(m[1]),float(m[2]),float(m[3]))
    R=[x for x in reps if x['fps']>=25 and x['clk'] and thread in x['t']]
    R=R[-last:] if last else R[len(R)//2:]
    pf=sum(x['fps'] for x in R); ms=sum(x['t'][thread]['cpu'] for x in R)*10/pf; pcs=collections.Counter()
    for x in R: pcs.update(x['t'][thread]['pcs'])
    return ms,pcs,R[0]['clk'],len(R)
mapd=None
if '--map' in sys.argv:
    i=sys.argv.index('--map'); mapd=delta_map(sys.argv[i+1],sys.argv[i+2])
A=syms(elfA); B=syms(elfB)
def table(run,S,mapd,last):
    ms,pcs,clk,n=prof(run,last); f=collections.Counter(); tot=sum(pcs.values())
    for pc,c in pcs.items():
        if mapd is not None:
            k=min(len(mapd)-1,max(0,(pc-0x1000)//0x400)); pc-=mapd[k]   # the address in the build the symbols are of
        i=bisect.bisect_right(S[0],pc)-1; f[S[1][i] if i>=0 else '?']+=c
    return ms,f,tot,clk,n
msA,fA,totA,clkA,nA=table(runA,A,None,0); msB,fB,totB,clkB,nB=table(runB,B,mapd,0)
ca,cb=clkA[0],clkB[0]
print('%s: %s, %d reports, %s %.2f ms a frame, %d samples'%(runA,clkA,nA,thread,msA,totA)); print('%s: %s, %d reports, %.2f ms a frame, %d samples'%(runB,clkB,nB,msB,totB))
rows=[]
for n in set(fA)|set(fB):
    a=msA*fA[n]/totA; b=msB*fB[n]/totB; M=(b*cb-a*ca)/(cb-ca)
    sa=msA*(fA[n]**0.5)/totA; sb=msB*(max(fB[n],1)**0.5)/totB; sig=((cb*sb)**2+(ca*sa)**2)**0.5/(cb-ca)   # one standard error, from the sample counts
    rows.append((M,a,b,fA[n],fB[n],n,sig))
K=collections.defaultdict(lambda:[0,0])
for M,a,b,na,nb,n,sig in rows: K[kind(n)][0]+=a; K[kind(n)][1]+=b
print('by kind of code:')
for k,(a,b) in sorted(K.items(),key=lambda x:-x[1][0]): print('   %-12s %6.2f -> %5.2f ms  ratio %.2f  does not follow the clock: %4.2f ms (%2.0f %%)'%(k,a,b,a/b if b else 0,(b*cb-a*ca)/(cb-ca),100*(b*cb-a*ca)/(cb-ca)/a))
print('all: %.2f -> %.2f, does not follow: %.2f ms'%(msA,msB,(msB*cb-msA*ca)/(cb-ca)))
print('| ms that do not follow the clock | ms at %d MHz | at %d MHz | ratio | samples | kind | function |'%(ca,cb)); print('|---|---|---|---|---|---|---|')
top=int(next((x.split('=')[1] for x in sys.argv if x.startswith('--top=')),28)); R=sorted(rows,reverse=True)
for M,a,b,na,nb,n,sig in R[:top]:
    print('| %.2f +-%.2f | %.2f | %.2f | %.2f | %d / %d | %s | `%s` |'%(M,sig,a,b,a/b if b else 0,na,nb,kind(n),short(n)))
sure=[r for r in rows if r[0]>2*r[6] and r[0]>0.03]
print('clearly above zero (more than two standard errors): %d functions, %.2f ms together; the first %d listed: %.2f ms; all functions: %d'%(len(sure),sum(r[0] for r in sure),top,sum(r[0] for r in R[:top]),len(rows)))
for k in ('machine','native','hand native'):
    v=sorted((r for r in rows if kind(r[5])==k),reverse=True); t=sum(r[0] for r in v)
    c=0; n50=0
    for r in v:
        c+=r[0]; n50+=1
        if c>=0.5*t: break
    print('   %s: %d functions, %.2f ms; half of it in the first %d'%(k,len(v),t,n50))
print('the other end (follow the clock, or better):')
for M,a,b,na,nb,n,sig in sorted(rows)[:8]: print('   %.2f | %.2f | %.2f | %d / %d | %s'%(M,a,b,na,nb,short(n)))
# families: the game's code by 64 KB of its addresses, the port's by what it does
def fam(n):
    m=re.search(r'sub_([0-9A-F]{8})',n)
    if m and kind(n)!='native':
        a=int(m.group(1),16)
        if 0x82246000<=a<0x8224C000: return 'game: scene interpreter (82246000-8224BFFF)'
        if 0x82250000<=a<0x82252000: return 'game: track object table (82250000-82251FFF)'
        if 0x823C0000<=a<0x823E0000: return 'game: its D3D library (823C0000-823DFFFF)'
        return 'game: %04Xxxxx'%(a>>16)
    if 'render_thread::' in n or 'QueueDraw' in n or 'Capture' in n or 'records::' in n or 'Records' in n: return 'port: handing draws to the render thread'
    if 'renut::gpu::native::' in n or 'Rr6' in n or '_Map_base' in n or 'Hashtable' in n: return 'port: state calls (textures, buffers, constants)'
    if n in ('memmove','memcpy','memset','_malloc_r','_free_r','malloc','free') or n.startswith('__'): return 'port: C library'
    return 'port: other'
F=collections.defaultdict(lambda:[0.0,0.0,0.0,0.0,0])
for M,a,b,na,nb,n,sig in rows:
    f=F[fam(n)]; f[0]+=M; f[1]+=a; f[2]+=b; f[3]+=sig*sig; f[4]+=1
print('by family:'); print('| Family | Functions | ms at %d MHz | at %d MHz | Does not follow the clock |'%(ca,cb)); print('|---|---|---|---|---|')
for k,(M,a,b,v,n) in sorted(F.items(),key=lambda x:-x[1][0]):
    if a>=0.25 or M>=0.08: print('| %s | %d | %.2f | %.2f | %.2f +-%.2f ms (%.0f %%) |'%(k,n,a,b,M,v**0.5,100*M/a if a else 0))
