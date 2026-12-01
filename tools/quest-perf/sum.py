# Medians of XR log windows: python3 sum.py <tag>-cockpit.txt <tag>-chase.txt ...
import re,sys,statistics as st
for path in sys.argv[1:]:
    t=open(path).read()
    def m(pat):
        v=[float(x) for x in re.findall(pat,t)]
        return st.median(v) if v else -1
    print('%-22s n%2d fps %.1f p50 %.2f | gpu %.2f main %.2f small %.2f | draw %.2f | passes %.1f resumes %.1f upbrk %.1f imgbrk %.1f uploads %.1f | prog %.0f'%(path.split('/')[-1][:-4],
     len(re.findall('tracked race',t)), m(r'tracked race: ([0-9.]+) fps'),m(r'frame p50 ([0-9.]+) ms'),m(r'GPU elapsed ([0-9.]+) ms'),m(r'main ([0-9.]+) \('),m(r'small ([0-9.]+) \('),
     m(r'draw ([0-9.]+) ms, snap'),m(r'XR passes/frame: ([0-9.]+)'),m(r'resumes/frame: ([0-9.]+)'),m(r'inside a pass ([0-9.]+), new'),m(r'new images inside a pass ([0-9.]+)'),m(r'uploads/frame ([0-9.]+)\n'),m(r'program=([0-9]+)')))
