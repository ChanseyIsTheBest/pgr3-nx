# branch_shape.py CENSUS GEN [THREAD]: of a thread's wrongly guessed branches (the branch census), what each one skips: a few
# register moves (it could be a select), stores or calls, a table jump, a loop's end. THREAD is the census's number (1: main).
import sys,re,glob,collections,os
sys.path.insert(0,os.path.dirname(os.path.abspath(__file__))); import miss_report as mr
census,gen=sys.argv[1:3]; thread=int(sys.argv[3]) if len(sys.argv)>3 else 1
S={}
for l in open(census):
    w=l.split()
    if w and re.fullmatch(r'[0-9A-F]{8}',w[0]) and int(w[7])==thread: S[int(w[0],16)]=(w[1],int(w[2]),int(w[3]),int(w[6]))
BR=re.compile(r'^\t+if \((.+)\) (goto (loc_[0-9A-F]{8});|return;|\{ .*\})\s*$'); LAB=re.compile(r'^(loc_[0-9A-F]{8}):')
PURE=re.compile(r'^\t+(?:(?:ctx\.|l_|ll_)?(?:r\d+|f\d+|cr\d+|xer|temp|ctr)\.\w+(?:\.\w+)? = [^;]*;|(?:ctx\.)?cr\d+\.compare<\w+>\([^;]*\);)\s*$')
shape={}
for path in glob.glob(gen+'/*_recomp.*.cpp'):
    L=open(path,encoding='utf-8',errors='replace').read().split('\n'); func=None; k=0
    for i,l in enumerate(L):
        m,c=mr.DEF.match(l),mr.LOC.match(l)
        if m:
            func=m.group(1) or m.group(2); k=0
            if not re.search(r'[0-9A-F]{8}$',func): func=None
        elif c and func: k=(int(c.group(1),16)-int(func[-8:],16))//4
        elif mr.NOTE.match(l): k+=1
        elif func and k:
            at=int(func[-8:],16)+4*(k-1)
            if at not in S or at in shape: continue
            b=BR.match(l)
            if not b:
                if l.lstrip().startswith('switch ('): shape[at]='table jump'
                continue
            if not b.group(3): shape[at]='return'; continue
            tgt=b.group(3); body=[]; kind=None
            for j in range(i+1,min(i+40,len(L))):
                x=L[j]
                if LAB.match(x):
                    kind='skip' if LAB.match(x).group(1)==tgt else 'other label'; break
                if mr.NOTE.match(x) or not x.strip() or re.match(r'^\t+REX_(?:LOOP_BARRIER|PF|VG)\w*\(.*\);?\s*$',x): continue
                body.append(x)
            if kind is None:
                # backward or far
                shape[at]='loop back' if int(tgt[4:],16)<=at else 'far forward'; continue
            if kind=='other label': shape[at]='to another block'; continue
            stmts=body
            if stmts and re.match(r'^\t+goto loc_[0-9A-F]{8};\s*$',stmts[-1]):
                # a diamond: the else arm from the target to the join
                join=re.search(r'loc_[0-9A-F]{8}',stmts[-1]).group(0); stmts=stmts[:-1]; arm=[]; ok=False
                for j2 in range(j+1,min(j+30,len(L))):
                    x=L[j2]
                    if LAB.match(x): ok=LAB.match(x).group(1)==join; break
                    if mr.NOTE.match(x) or not x.strip(): continue
                    arm.append(x)
                if not ok: shape[at]='to another block'; continue
                stmts=stmts+arm
            if not stmts: shape[at]='empty'; continue
            pure=all(PURE.match(x) and 'REX_LOAD' not in x and 'REX_STORE' not in x for x in stmts)
            loads=all(PURE.match(x) and 'REX_STORE' not in x for x in stmts)
            n=len(stmts)
            shape[at]=('moves only, %s'%('1-3' if n<=3 else '4-8' if n<=8 else '9+')) if pure else ('moves and loads' if loads else 'stores, calls or more branches')
tot=sum(v[3] for v in S.values()); by=collections.Counter(); byn=collections.Counter(); coin=collections.Counter()
for at,(k,n,taken,w16) in S.items():
    sh=shape.get(at,'not found'); by[sh]+=w16; byn[sh]+=1
    if w16>=0.2*n: coin[sh]+=w16
print('thread %d: %d branch sites, wrong guesses by the shape of what the branch skips (16 outcomes of history):'%(thread,len(S)))
for sh,w in by.most_common(): print('   %-36s %5.1f %% of the wrong guesses (%4d sites); of them at coin-flip branches %4.1f %%'%(sh,100*w/tot,byn[sh],100*coin[sh]/tot))
