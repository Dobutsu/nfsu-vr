# Per-pass GPU table from gpu-passes.csv (NFSU2_VR_GPU_PROFILE=2): python3 passes.py <tag>-cockpit.csv
import csv,sys,statistics as st,collections
rows=list(csv.DictReader(open(sys.argv[1])))
fr=collections.defaultdict(list)
for r in rows: fr[r['frame']].append(r)
cnt=collections.Counter(len(v) for v in fr.values()); n=cnt.most_common(1)[0][0]
sel=[v for v in fr.values() if len(v)==n]
print('frames',len(fr),'typical passes',n,'(%d frames)'%len(sel))
for i in range(n):
    ps=[v[i] for v in sel]; r=ps[0]
    print('%2d kind%s %s z%s %sx%s L%s draws %5.0f vtx %6.0f blend %4s sh %s  %.3f ms'%(i,r['kind'],r['color_va'],r['depth_va'][:8],r['width'],r['height'],r['layers'],st.median(int(p['draws']) for p in ps),st.median(int(p['vertices']) for p in ps),r['blend_draws'],r['first_shader'],st.median(float(p['gpu_ms']) for p in ps)))
print('sum %.2f'%st.median(sum(float(p['gpu_ms']) for p in v) for v in sel))
