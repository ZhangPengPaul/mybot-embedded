#!/usr/bin/env python3
"""Bake the original lamp character, ambient light and an OFL CJK subset into RGB565 + A8."""
import argparse
from pathlib import Path
import struct, re

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("font", type=Path, help="Path to the OFL NotoSansSC-Regular.ttf (see DEPENDENCIES.md)")
font = parser.parse_args().font
if not font.is_file():
    parser.error("The specified font file does not exist")

# The optional art dependencies are not required for firmware builds or --help.
import numpy as np
from PIL import ImageFont
from fontTools.ttLib import TTFont

root = Path(__file__).resolve().parents[1]
out = root / "boards/mosaico/components/board/display"
rng = np.random.default_rng(4816)
def sat(a): return np.clip(a, 0., 1.)
def glow(x,y,w,h):
    return np.exp(-((X-x)/w)**2-((Y-y)/h)**2)[...,None]
def rgb(color):return np.array(color,dtype=float)
def mix(a,b,t):return a+(b-a)*t
def rgb565(im):
    # Stable sub-LSB dither avoids visible contouring on the OLED.
    d = (rng.random((*im.shape[:2],1))-.5)*np.array([7,3,7])
    r,g,b=np.moveaxis(np.clip(im+d,0,255).astype(np.uint16),2,0)
    return (((r>>3)<<11)|((g>>2)<<5)|(b>>3)).astype('<u2').tobytes()

# Twilight with a pool of warm bounce light. No user capture or online assets.
Y,X = np.mgrid[:480,:480].astype(float)
bg = rgb([14,14,21])+glow(247,111,292,224)*rgb([20,18,24])
bg += glow(204,201,159,129)*rgb([59,32,11])
bg += glow(250,212,224,98)*rgb([22,10,2])
bg += glow(230,279,154,12)*rgb([41,17,2])
bg -= glow(240,276,82,6)*rgb([47,22,4])
bg += glow(408,-24,175,210)*rgb([6,9,15])
bg += glow(-26,475,200,180)*rgb([9,5,5])
for i in range(88):
    x,y = rng.uniform(12,468),rng.uniform(67,279)
    if 114<x<366:continue
    r=rng.uniform(.3,1.2)
    bg += glow(x,y,r,r)*rgb([212,175,123])*rng.uniform(.15,.64)
    bg += glow(x,y,r*3,r*3)*rgb([16,12,6])
buf = bytearray(64)
buf.extend(rgb565(bg))
# A small warm lamp with a folded flick of light, soft translucent edge and an asymmetric sheen.
Y,X = np.mgrid[:232,:256].astype(float)
x,y = (X-128)/111,(Y-130)/83
body = ((np.abs(x/(1+.076*y))**2.36 + np.abs(y)**2.28)**(1/2.32)-1)*83
def ellipse(x,y,rx,ry,a):
    x,y=X-x,Y-y
    return (np.sqrt(((x*np.cos(a)+y*np.sin(a))/rx)**2+((y*np.cos(a)-x*np.sin(a))/ry)**2)-1)*min(rx,ry)
def union(a,b,k):
    return np.minimum(a,b)-np.maximum(k-np.abs(a-b),0)**2/(4*k)
# Two organically joined curves, continuous with the head silhouette.
body=union(body,ellipse(119,43,14,27,-.56),11)
body=union(body,ellipse(144,44,13,24,.88),10)
rim=sat(1+body/17)[...,None]
z= np.sqrt(sat(1-x*x-y*y))
t=sat(.46+.40*y+.11*x-.16*z)[...,None]
peach=mix(rgb([255,241,174]),rgb([255,154,60]),t)
peach=mix(peach,rgb([221,83,41]),sat((y-.17)*.83+.16*x)[...,None])
peach+=glow(90,83,88,57)*rgb([14,30,37])
peach+=glow(53,125,26,67)*rgb([11,4,3])
peach+=glow(180,165,78,32)*rgb([14,0,-4])
peach=mix(peach,rgb([255,205,103]),rim*.72)
peach=mix(peach,rgb([255,252,213]),(rim**3)*.74)
peach+=glow(118,16,60,39)*rgb([0,15,47])
peach-=glow(130,33,9,16)*rgb([0,13,18])
for a,b in [(60,155),(197,155)]:
    peach-=glow(a,b,24,13)*rgb([0,35,11])
peach+=glow(88,74,36,13)*rgb([16,13,23])
peach+=glow(154,203,69,10)*rgb([16,11,8])
# Soft edge: lower halo is amber, upper rim is luminous cream.
alpha=sat(.55-body)
a2=.39*np.exp(-np.maximum(0,body)/7)
mask=alpha+(1-alpha)*a2
peach=mix(rgb([255,154,55]),peach,alpha[...,None])
buf.extend(rgb565(peach))
buf.extend(np.rint(mask*255).astype('u1').tobytes())
# Include both languages, even when the build uses the default English UI.
sources=[root/'components/board_api/include/ui_strings.def',out/'companion.c',out/'scene.c',root/'main/main.cpp']
charset=set(range(32,127))
for src in sources:
    for s in re.findall(r'"([^"\n]+)"',src.read_text()):
        charset.update(ord(c) for c in s if ord(c)>127)
missing=charset-set(TTFont(font).getBestCmap())
assert not missing, list(map(chr,missing))
for level,px in enumerate((18,22,29,58)):
    chars=sorted(charset) if px<50 else list(map(ord, '0123456789'))
    f=ImageFont.truetype(str(font),px*2)
    base=len(buf)
    struct.pack_into('<II', buf, level*8,base,len(chars))
    buf.extend(bytes(12*len(chars)))
    for i,cp in enumerate(chars):
        c=chr(cp)
        sw=0 if px==18 else 1 if px<50 else 2
        m,(x,y)=f.getmask2(c,mode='L',anchor='ls',stroke_width=sw,stroke_filled=True)
        w,h=m.size
        cov=np.array(m).reshape(h,w)
        cov=np.pad(cov,[(0,h%2),(0,w%2)],'constant')
        h,w=cov.shape[0]//2,cov.shape[1]//2
        a=np.rint(cov.reshape(h,2,w,2).mean(axis=(1,3))).astype('u1')
        adv=round(f.getlength(c)/2)
        struct.pack_into('<HbbBBBBI',buf,base+i*12,cp,round(x/2),round(y/2+px*.386),w,h,adv,0,len(buf))
        buf.extend(a.tobytes())
    buf.extend(bytes((-len(buf))%4))
struct.pack_into('<II',buf,32,0x314B5053,len(buf))
(out/'companion.bin').write_bytes(buf)
print('companion.bin',len(buf),'bytes,',len(charset),'glyphs per text size')
