#!/usr/bin/env python3
"""Generate VitaLuna's fixed-pixel UI raster assets from locally installed Adventor.
Requires Pillow and fontTools; no network, no original font binaries bundled.
"""
import argparse, hashlib, re
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
from fontTools.agl import toUnicode

ROOT=Path(__file__).resolve().parents[1]
W,H=1024,512
FACES=[(False,14),(False,16),(False,17),(False,18),(False,20),(True,20),(True,22),(True,26),(True,48)]

def generate(fontdir):
    pages=[]; coords=[]; glyphs=[]; faces=[]; kerns=[]; provenance=[]
    for bold in (False,True):
        stem='qagb' if bold else 'qagr'; p=fontdir/(stem+'.pfb'); a=fontdir/(stem+'.afm')
        provenance.extend(f'{f.name} SHA256 {hashlib.sha256(f.read_bytes()).hexdigest()}' for f in (p,a))
        afm=a.read_text(encoding='latin1'); names={}
        for name in re.findall(r'\bN (\S+) ;',afm):
            try: u=toUnicode(name)
            except Exception: continue
            if len(u)==1 and (32<=ord(u)<=0x24f or 0x2000<=ord(u)<=0x206f or ord(u) in [0x20ac,0x2122,0x2212,0x2192]): names[name]=ord(u)
        codes=sorted(set(names.values())|{32,63,0x2026})
        pairs={}
        for l,r,k in re.findall(r'^KPX (\S+) (\S+) (-?\d+)',afm,re.M):
            if l in names and r in names: pairs[(names[l]<<16)|names[r]]=int(k)
        first=len(kerns);kerns.extend(sorted(pairs.items()));
        for weight,px in FACES:
            if weight!=bold:continue
            f=ImageFont.truetype(str(p),px,layout_engine=ImageFont.Layout.BASIC)
            start=len(glyphs); subset=codes if px<=26 else list(range(32,127))+[0x2026]
            for cp in sorted(set(subset)|set(range(0xe000,0xe004))):
                if cp>=0xe000:
                    n=max(9,px-3); im=Image.new('L',(n,n)); d=ImageDraw.Draw(im); m=1;t=n-2;mid=n//2
                    if cp==0xe000: d.line((m,m,t,t),fill=255,width=2);d.line((m,t,t,m),fill=255,width=2)
                    if cp==0xe001:d.ellipse((m,m,t,t),outline=255,width=2)
                    if cp==0xe002:d.line((mid,m,t,t,m,t,mid,m),fill=255,width=2)
                    if cp==0xe003:d.rectangle((m,m,t,t),outline=255,width=2)
                    left=0;top=-n+1;advance=(n+3)*64
                else:
                    ch=chr(cp); left,top,right,bottom=f.getbbox(ch,anchor='ls'); advance=round(f.getlength(ch)*64)
                    im=Image.new('L',(max(0,right-left),max(0,bottom-top)))
                    if im.width and im.height:ImageDraw.Draw(im).text((-left,-top),ch,font=f,fill=255,anchor='ls')
                # Tight ink bounds preserve bearing and eliminate blank texture margins.
                box=im.getbbox()
                if box:
                    left+=box[0];top+=box[1];im=im.crop(box)
                else: im=Image.new('L',(0,0))
                w,h=im.size;x=y=page=0
                if w and h:
                    if not pages:pages.append(Image.new('L',(W,H)));coords.append([0,0,0])
                    for page,(xx,yy,row) in enumerate(coords):
                        if xx+w+4>W:xx=0;yy+=row;row=0
                        if yy+h+4<=H:break
                    else:
                        page=len(pages);pages.append(Image.new('L',(W,H)));coords.append([0,0,0]);xx=yy=row=0
                    x,y=xx+2,yy+2;pages[page].paste(im,(x,y));coords[page]=[xx+w+4,yy,max(row,h+4)]
                glyphs.append((cp,page,x,y,w,h,left,-top,advance))
            faces.append((int(bold),px,start,len(glyphs)-start,first,len(kerns)-first))
    # Fixed size and exact length permit simple bounded runtime loading.
    out=ROOT/'data/ui-atlas.bin';out.write_bytes(b''.join(p.tobytes() for p in pages))
    hdr=ROOT/'src/ui_atlas_data.h';hdr.write_text('#pragma once\n#include <cstdint>\nnamespace vl {\nstruct AtlasGlyph {uint16_t cp,page,x,y,w,h; int16_t left,top,advance;};\nstruct AtlasFace {int bold,px,start,count,kernStart,kernCount;};\nstruct AtlasKern {uint32_t pair; int16_t units;};\n'+f'constexpr int atlasW={W},atlasH={H},atlasPages={len(pages)};\n'+ 'inline constexpr AtlasGlyph atlasGlyphs[]={\n'+',\n'.join('{'+','.join(map(str,g))+'}' for g in glyphs)+'\n};\ninline constexpr AtlasFace atlasFaces[]={\n'+',\n'.join('{'+','.join(map(str,g))+'}' for g in faces)+'\n};\ninline constexpr AtlasKern atlasKerns[]={\n'+',\n'.join('{'+','.join(map(str,g))+'}' for g in kerns)+'\n};\n}\n')
    (ROOT/'data/ui-atlas-provenance.txt').write_text('VitaLuna UI raster atlas, derived from TeX Gyre Adventor 2.501\n'+ '\n'.join(provenance)+'\nPillow '+__import__('PIL').__version__+'; offline FreeType rasterisation; custom controller icons.\n')
    print(len(pages),'pages;',len(glyphs),'glyphs;',len(kerns),'kerning pairs;',out.stat().st_size,'bytes')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--fontdir',type=Path,default=Path('/usr/share/fonts/X11/Type1'));generate(p.parse_args().fontdir)
