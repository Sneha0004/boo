"""Usage: check.py <reference folder> <test output folder>"""
import sys, csv
from PIL import Image
ref, out = sys.argv[1:]; bad = 0
for n in ['01-idle','02-nudge-right','03-nudge-left','04-twirl','05-held-dragged-right','06-asleep','07-asleep-one-web','08-asleep-two-webs-spider']:
    a = Image.open(f'{ref}/{n}.png').convert('RGBA').getdata(); raw = open(f'{out}/{n}.raw','rb').read()
    worst = off = 0
    for i, (r,g,b,al) in enumerate(a):
        want = [round(c*al/255) for c in (b,g,r)] + [al]
        d = max(abs(x-y) for x,y in zip(want, raw[i*4:i*4+4])); worst = max(worst,d); off += d > 1
    print(f'{n}: largest difference {worst}, pixels off by more than 1: {off}'); bad += worst > 3
for n in ['trace-come-here','trace-throw','trace-follow']:
    A = [r for r in csv.reader(open(f'{ref}/{n}.csv')) if r[0][0].isdigit()]; B = list(csv.reader(open(f'{out}/{n}.csv')))
    assert len(A) == len(B)
    w = max(abs(float(x)-float(y)) for a,b in zip(A,B) for x,y in zip(a[4:9], b[1:6])); s = sum(a[9]!=b[6] for a,b in zip(A,B))
    print(f'{n}: largest difference {w:.5f}, wrong states {s}'); bad += w > .01 or s
sys.exit(bool(bad))
