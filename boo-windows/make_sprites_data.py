"""Packs the sprite strips into src/sprite_data.h: a palette (premultiplied BGRA) and run-length indexes."""
import sys
from PIL import Image
out=['// Made by make_sprites_data.py. Do not edit.','#pragma once','#include <cstdint>']
for n in ['idle','nudge','twirl','sleep']:
    im=Image.open(f'{sys.argv[1]}/{n}.png').convert('RGBA'); pal={}; runs=[]
    for r,g,b,a in im.getdata():
        m=lambda c:(c*a+127)//255
        i=pal.setdefault(a<<24|m(r)<<16|m(g)<<8|m(b),len(pal))
        if runs and runs[-1][1]==i and runs[-1][0]<255: runs[-1][0]+=1
        else: runs.append([1,i])
    assert len(pal)<65536
    big = len(pal)>256
    print(n,im.size,len(pal),len(runs))
    out.append(f'static const int {n}_w={im.width};')
    out.append(f'static const uint32_t {n}_pal[]={{'+','.join(hex(c) for c in pal)+'};')
    out.append(f'static const uint16_t {n}_runs[]={{'+','.join(f'{c},{i}' for c,i in runs)+'};')
open('src/sprite_data.h','w').write('\n'.join(out)+'\n')
