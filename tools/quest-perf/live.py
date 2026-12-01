# Stats of a live play log (nfsu2.log pulled after the user played): per 120-frame window fps, GPU, draw.
#   python3 live.py nfsu2.log ["[('race1',start_line,end_line),...]"]
import re,sys,statistics as st
L=open(sys.argv[1]).read().split('\n')
segs=eval(sys.argv[2]) if len(sys.argv)>2 else [('all',0,10**9)]
cur={}; rows=[]
for i,l in enumerate(L):
    m=re.search(r'draw ([0-9.]+) ms.*GPU elapsed ([0-9.]+)',l)
    if m: cur['draw'],cur['gpu']=map(float,m.groups())
    m=re.search(r'main ([0-9.]+) \(\d+\), reflection ([0-9.]+)',l)
    if m: cur['main'],cur['refl']=map(float,m.groups())
    m=re.search(r'tracked race: ([0-9.]+) fps, frame p50 ([0-9.]+) ms, p95 ([0-9.]+)',l)
    if m and 'gpu' in cur: rows.append((i,float(m.group(1)),float(m.group(3)),dict(cur)))
def q(v,p): v=sorted(v); return v[min(len(v)-1,int(p*len(v)))]
for name,a,b in segs:
    r=[x for x in rows if a<=x[0]<b]
    if len(r)<3: continue
    fps=[x[1] for x in r]; g=[x[3]['gpu'] for x in r]; d=[x[3]['draw'] for x in r]
    print('%-18s окон %3d | fps мед %.1f  10%% %.1f  мин %.1f  >=70: %3d%% | GPU мед %.2f  90%% %.2f | draw мед %.2f  90%% %.2f'%(name,len(r),st.median(fps),q(fps,0.1),min(fps),100*sum(f>=70 for f in fps)/len(fps),st.median(g),q(g,0.9),st.median(d),q(d,0.9)))
