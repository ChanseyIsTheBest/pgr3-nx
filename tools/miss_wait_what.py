# miss_wait_what.py SITES.tsv CENSUS GEN TRACE...: what the cache model's threads wait for: the loads that stand longest, by function,
# with the data they read. SITES.tsv is tools/value_sites.py's table of the recording's sites, CENSUS miss_replay's --census output, GEN the
# generated code the recording was made from, TRACE the recording's miss_trace_N.bin files.
import numpy as np,collections,re,sys,os
site={}
SITES,CENSUS,GEN=sys.argv[1:4]; TRACES=sys.argv[4:]
for l in open(SITES):
    p=l.rstrip('\n').split('\t'); site[int(p[0])]=p
# the instruction's text: the note above the site's line in the generated code
notes={}
def note(sid):
    p=site.get(sid)
    if not p: return ''
    f=os.path.join(GEN,p[1])
    if f not in notes: notes[f]=open(f,encoding='utf-8',errors='replace').read().split('\n')
    L=notes[f]; k=int(p[2])-1
    for j in range(k,max(k-14,0),-1):
        m=re.match(r'^\t// ([a-z][\w.]*.*)$',L[j])
        if m: return m.group(1).strip()
    return ''
rows=[]; heads=[]
for l in open(CENSUS,errors='replace'):
    if l.startswith('#'): heads.append(l); continue
    head,_,tail=l.partition(' | '); w=head.split()
    if len(w)>=5 and w[0].isdigit() and int(w[-2])>0: rows.append((int(w[-2]),int(w[0]),int(w[-4]),int(w[-3])))
rows.sort(reverse=True); tot=sum(r[0] for r in rows)
tr=[np.fromfile(f,dtype=np.uint32).reshape(-1,3) for f in TRACES]
A=np.concatenate(tr); ea=A[:,0]; sid=A[:,2]&0xFFFFF; th=A[:,2]>>24
order=np.argsort(sid,kind='stable'); ss=sid[order]; bounds=np.searchsorted(ss,np.arange(ss.max()+2))
def of(s):
    i=order[bounds[s]:bounds[s+1]]; return ea[i],th[i]
names={1:'audio mixing',2:'main',7:'sound control',12:'animation',3:'streaming',4:'streaming'}
print('the model\'s waiting for late loads, %d traces: %d units of 160 cycles'%(len(TRACES),tot))
byf=collections.defaultdict(lambda:[0,0,set(),collections.Counter(),[]])
for st_,s,n,l1 in rows:
    p=site.get(s)
    if not p: continue
    e,t=of(s)
    f=byf[p[3]]; f[0]+=st_; f[1]+=n; f[3].update(t.tolist()[:2000]); f[4].append((st_,s,n,l1,e))
out=[]
for fn,(st_,n,_,thc,sites) in sorted(byf.items(),key=lambda x:-x[1][0])[:14]:
    alle=np.concatenate([x[4] for x in sites]); lines=np.unique(alle>>6); t=thc.most_common(1)[0][0]
    views=collections.Counter(((alle>>28)&0xF).tolist()).most_common(2)
    print('sub_%s  %s thread  %4.1f %% of all waiting; %d accesses a second at its waiting loads, over %d different 64-byte lines (%.0f KB), in %s'%(fn,names.get(t,'thread %d'%t),100*st_/tot,len(alle)//len(TRACES),len(lines),len(lines)*64/1024,', '.join('0x%X0000000 %.0f%%'%(v,100*c/len(alle)) for v,c in views)))
    for st2,s,n2,l1,e in sorted(sites,key=lambda x:-x[0])[:3]:
        d=np.diff(e.astype(np.int64)); reg=float((np.abs(d)<=256).mean()) if len(d) else 0
        print('      %-34s %4.1f %%  %7d visits a second, %4.1f %% of them miss the first cache, %d lines; next address within 256 bytes %2.0f %%'%(note(s)[:34],100*st2/tot,n2//len(TRACES),100*l1/max(1,n2),len(np.unique(e>>6)),100*reg))
