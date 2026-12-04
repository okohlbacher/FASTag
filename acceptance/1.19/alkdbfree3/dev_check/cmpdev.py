import csv, json, sys
from pathlib import Path
B='/scratch/kohlbach/alkdbfree3/'
jobs=list(csv.DictReader(open(B+'jobs_dev_all.tsv'),delimiter='\t'))
def rep(f):
    d={}
    if not Path(f).exists(): return None
    for l in open(f):
        p=l.rstrip('\n').split('\t')
        if len(p)>=4: d[(p[0],p[1])]=(p[2],p[3])
    return d
def call(d):
    if d is None: return 'no_report'
    if d.get(('alkylation_tags_call','status'),('',))[0]=='call': return d[('alkylation_tags_call','reagent')][0]
    return 'no_call:'+d.get(('alkylation_tags_call','reason'),('?',))[0]
rc_bad=0; rows=[]
from collections import Counter
vo=Counter(); vn=Counter(); trans=Counter()
for j in jobs:
    n=j['name']
    st=json.loads(open(B+f'dev_new/BRG15/{n}/status.json').read())
    if st['rc']!=0: rc_bad+=1
    o=rep(B+f'dev_old/arms2/BRG15r/{n}/alkt.tsv'); nw=rep(B+f'dev_new/BRG15/{n}/alkt.tsv'); br=rep(B+f'dev_old/arms2/BR/{n}/alkt.tsv')
    gv=lambda d: (d or {}).get(('alkt_form','immonium_gate.verdict'),('-','-'))
    co,cn,cb=call(o),call(nw),call(br)
    vo[gv(o)[0]]+=1; vn[gv(nw)[0]]+=1; trans[(gv(o)[0],gv(nw)[0])]+=1
    if co!=cn or gv(o)[0]!=gv(nw)[0]:
        rows.append((n,j['truth'],cb,co,cn,gv(o),gv(nw),(nw or {}).get(('alkt_form','immonium_gate.reference'))))
print('runs',len(jobs),'rc!=0',rc_bad)
print('old verdicts',dict(vo)); print('new verdicts',dict(vn)); print('transitions',dict(trans))
for r in rows: print(*r,sep=' | ')
import statistics as S
dr=[]; ds=[]; rr=[]
for j in jobs:
    n=j['name']; o=rep(B+f'dev_old/arms2/BRG15r/{n}/alkt.tsv'); nw=rep(B+f'dev_new/BRG15/{n}/alkt.tsv')
    if not o or not nw: continue
    if o.get(('alkt_form','immonium_gate.verdict'),('-',))[0]!='pass': continue
    c=o[('alkylation_tags_call','reagent')][0]
    a=o.get(('alkt_form','immonium.'+c)); b=nw.get(('alkt_form','immonium.'+c))
    if a and b and a[0]!='-' and b[0]!='-': dr.append(float(b[0])-float(a[0])); ds.append(int(b[1])/max(1,int(a[1])))
    ra=o.get(('alkt_form','immonium_gate.reference')); rb=nw.get(('alkt_form','immonium_gate.reference'))
    if ra and rb and ra[0]!='-' and rb[0]!='-': rr.append(float(rb[0])-float(ra[0]))
print('rate change (new-old) of called form, pass runs: n',len(dr),'median',S.median(dr),'min',min(dr),'max',max(dr))
print('seeable ratio new/old: median',S.median(ds),'min',min(ds))
print('reference share change: median',S.median(rr),'min',min(rr),'max',max(rr))
