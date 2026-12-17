# branch_report.py CENSUS LOG GEN [FROM]: the branch census (app/src/cpu/branch_census.cpp, logs/branch_census.txt) by thread, by
# function and by branch. LOG is the run's log (its frame counts), GEN the generated code (the functions' addresses), FROM the
# second of the run the counts started at (236).
import sys,re,glob,collections,bisect,os
census,log,gen=sys.argv[1:4]
secs=0; threads=[]; sites=[]
for l in open(census):
    if l.startswith('# pgr3-nx branch census'): secs=float(re.search(r'([\d.]+) s',l)[1]); continue
    w=l.split()
    if not w or w[0]=='#': continue
    if w[0]=='thread': threads.append([int(x) for x in w[1:]]); continue
    sites.append((int(w[0],16),w[1])+tuple(int(x) for x in w[2:]))
import datetime
T=lambda x: datetime.datetime.strptime(x,'%Y-%m-%d %H:%M:%S.%f')
L=open(log,encoding='utf-8',errors='replace').read()
t0=T(re.search(r'^\[([\d\- :.]+)\]',L,re.M)[1]); frm=float(sys.argv[4]) if len(sys.argv)>4 else 236.0
fr=[(( T(m[1])-t0).total_seconds(),float(m[2]),int(m[3])) for m in re.finditer(r'\[([\d\- :.]+)\] \[info\] \[core\] \[t\d+\] \[renut\] ([\d.]+) s: (\d+) game frames',L)]
frames=sum(n*max(0.0,min(t,frm+secs)-max(t-d,frm))/d for t,d,n in fr); fps=frames/secs
funcs=[]; notes={}
for f in glob.glob(gen+'/*_recomp.*.cpp'):
    for l in open(f,encoding='utf-8',errors='replace'):
        m=re.match(r'^DEFINE_REX_FUNC\w*\(sub_([0-9A-F]{8})\) \{',l)
        if m: funcs.append(int(m[1],16))
funcs.sort()
def fn(a):
    i=bisect.bisect_right(funcs,a)-1; return funcs[i] if i>=0 else 0
NS=15.7   # a wrong guess: about 16 cycles at 1,020 MHz
print('branch census: %.0f s of the race on the PC, %.0f game frames (%.1f fps: the census build is slow); a wrong guess taken as 16 cycles (15.7 ns on the Switch)'%(secs,frames,fps))
print('main and animation threads are counted per game frame; the sound threads run by the clock: per 1/30 s')
byth=collections.defaultdict(lambda:[0,0,0,0,0,0,collections.Counter()])
for a,k,n,taken,wo,w12,w16,th in sites:
    t=byth[th]
    if k=='b': t[0]+=n; t[1]+=wo; t[2]+=w12; t[3]+=w16
    else: t[4]+=n; t[5]+=w12
    t[6][fn(a)]+=n
known={0x82249D70:'main',0x82246A88:'main',0x82279B78:'main',0x8226E568:'animation',0x8225FA20:'animation',0x823BB6E0:'sound control',0x823BBE18:'sound control',0x82410420:'audio mixing',0x82412BF8:'audio mixing',0x821B0AA8:'streaming',0x824F4AC8:'a waiting loop'}
def tname(t):
    for f,_ in byth[t][6].most_common(40):
        if f in known: return known[f]
    return 'thread %d'%t
print('| Thread | Branches a frame | Guessed wrong: by the branch alone | with 12 outcomes of history | with 16 | Table jumps a frame | wrong (after the same two jumps) | ms a frame lost (12 / 16) |'); print('|---|---|---|---|---|---|---|---|')
for t,v in sorted(byth.items(),key=lambda x:-x[1][0])[:8]:
    if v[0]<secs*1000: continue
    per=(lambda x:x/secs/30.0) if tname(t) in ('sound control','audio mixing','streaming') else (lambda x:x/secs/fps)
    print('| %s | %.0f | %.1f %% | %.1f %% | %.1f %% | %.0f | %.1f %% | %.2f / %.2f |'%(tname(t),per(v[0]),100*v[1]/max(1,v[0]),100*v[2]/max(1,v[0]),100*v[3]/max(1,v[0]),per(v[4]),100*v[5]/max(1,v[4]),per(v[2]+v[5])*NS/1e6,per(v[3]+v[5])*NS/1e6))
byf=collections.Counter(); byfn=collections.Counter(); fth={}
def rate(th): return secs*30.0 if tname(th) in ('sound control','audio mixing','streaming') else secs*fps
for a,k,n,taken,wo,w12,w16,th in sites:
    byf[fn(a)]+=w12; byfn[fn(a)]+=n; fth[fn(a)]=th
tot=sum(byf.values())
print('by function (wrong guesses with 12 outcomes of history; share of all, per frame, ms a frame):')
for f,w in byf.most_common(16): print('   sub_%08X  %-14s %5.1f %%  %7.0f wrong a frame of %8.0f branches (%4.1f %%)  %.3f ms'%(f,tname(fth[f]),100*w/tot,w/rate(fth[f]),byfn[f]/rate(fth[f]),100*w/max(1,byfn[f]),w/rate(fth[f])*NS/1e6))
print('the worst branches (address, kind, times a frame, taken, wrong: alone / 12 / 16):')
for a,k,n,taken,wo,w12,w16,th in sorted(sites,key=lambda s:-s[5])[:24]:
    print('   %08X in sub_%08X %-13s %s %7.0f a frame, taken %3.0f %%, wrong %4.1f / %4.1f / %4.1f %%   %.3f ms a frame'%(a,fn(a),tname(th),'jump  ' if k=='t' else 'branch',n/rate(th),100*taken/max(1,n),100*wo/n,100*w12/n,100*w16/n,w12/rate(th)*NS/1e6))
