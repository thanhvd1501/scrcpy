"""Bake the static studio canvas; not called during build or normal operation.
Design tool only: Python 3 + numpy + Pillow. No external artwork or network.
"""
from pathlib import Path
import re
import numpy as np
from PIL import Image, ImageFilter, ImageEnhance

def main():
    dst = Path(__file__).resolve().parents[1] / "qml" / "art"
    dst.mkdir(parents=True, exist_ok=True)
    W, H = 1240, 800
    y, x = np.mgrid[0:H, 0:W]
    x = x / (W - 1); y = y / (H - 1)
    theme=(dst.parents[0]/'GlassTheme.qml').read_text(encoding='utf-8')
    def color(key):
        value=re.search(r'property color '+key+r': "#([0-9a-fA-F]{6})"',theme).group(1)
        return np.array([int(value[i:i+2],16) for i in (0,2,4)])
    def num(key): return float(re.search(r'property (?:int|real) '+key+r': ([.0-9]+)',theme).group(1))
    t = (0.4*x + 0.6*y)[...,None]
    rgb = (1-t)*color('canvasStart') + t*color('canvasEnd')
    for cx, cy, sx, sy, tint in [
        (0.035,0.17,.40,.54,color('ambientCyan')*.52), (.70,.18,.36,.36,color('ambientBlue')*.43),
        (.89,.77,.51,.34,color('ambientIndigo')*.49)]:
        glow = np.exp(-((x-cx)/sx)**2-((y-cy)/sy)**2)
        rgb += glow[...,None]*tint
    # Long, defocused refraction arcs. They frame the content, not the text.
    for offset, width, tint, phase in [
        (.025,.064,[2,29,33],.22),(-.05,.040,[8,19,27],.00),(.012,.020,[10,10,22],.66)]:
        path = .59 - .22*np.cos((x+.14+phase)*np.pi*1.75) - .31*x + offset
        weight = np.exp(-((y-path)/width)**2)
        rgb += weight[...,None]*tint
    # Deterministic dither prevents 8-bit gradient banding.
    dither=np.random.default_rng(27).uniform(-.47,.47,(H,W,1))
    img=Image.fromarray(np.uint8(np.clip(np.rint(rgb+dither),0,255)))
    img.save(dst / "studio-canvas.jpg", quality=94, subsampling=0, optimize=True)
    glass=ImageEnhance.Color(img.filter(ImageFilter.GaussianBlur(num('frostPx')))).enhance(num('saturation'))
    glass.save(dst / "studio-frost.jpg", quality=94, subsampling=0, optimize=True)
    # A directional inner bevel, tiled with native nine-slice BorderImage.
    for name,r,depth in [('pane',22,3.0),('card',16,2.4),('control',14,2.0),('tiny',8,1.5)]:
        n=84
        yy,xx=np.mgrid[0:n,0:n]
        dx=abs(xx-(n-1)/2)-(n/2-r)
        dy=abs(yy-(n-1)/2)-(n/2-r)
        dist=np.hypot(np.maximum(dx,0),np.maximum(dy,0))+np.minimum(np.maximum(dx,dy),0)-r
        near=np.maximum(0,-dist)
        cone=0.80*np.exp(-((xx-8)/30)**2-((yy-8)/29)**2)+0.53*np.exp(-((xx-74)/26)**2-((yy-72)/25)**2)
        a=np.clip((cone*(0.67*np.exp(-((near-1.5)/1.5)**2)+0.30*np.exp(-((near-3)/depth)**2)))*np.clip(.5-dist,0,1),0,1)
        img=np.zeros((n,n,4),dtype=np.uint8)
        img[:,:,:3]=[217,247,255]; img[:,:,3]=np.rint(a*255).astype(np.uint8)
        Image.fromarray(img).save(dst/('bevel-'+name+'.png'),optimize=True)
if __name__ == "__main__":
    main()
