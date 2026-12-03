#!/usr/bin/env python3
"""Convert four original native VC textures into reproducible IV-ready DDS chains.

This is a deterministic native game-asset conversion: preserve the decoded
original artwork, resize 64 -> 128, retain alpha, and supply all mip levels.
No generated/reconstructed newspaper lettering or replacement artwork.
"""
from pathlib import Path
import hashlib
import io
import json
import struct
import sys
from PIL import Image, ImageDraw

sys.dont_write_bytecode = True
SOURCE = None
OUT = None
NAMES = {'newspaper01_64':'vc_newspaper01', 'newspaper02_64':'vc_newspaper02',
         'gameleaf01_64':'vc_gameleaf01', 'gameleaf02_64':'vc_gameleaf02'}
sha = lambda b: hashlib.sha256(b).hexdigest()


def resize(im, size):
    # Filter premultiplied color to keep dark/transparent leaf borders from
    # contaminating visible edge colors. Pillow RGBa stores premultiplied RGBA.
    return im.convert('RGBa').resize(size, Image.Resampling.LANCZOS).convert('RGBA')


def dds(im):
    images = [im]
    while images[-1].width > 1 or images[-1].height > 1:
        p = images[-1]
        images.append(resize(p, (max(1,p.width//2), max(1,p.height//2))))
    # D3DFMT_A8R8G8B8, little-endian BGRA, uncompressed full mip chain.
    header = [124,0x2100f,im.height,im.width,im.width*4,0,len(images)] + [0]*11
    header += [32,0x41,0,32,0x00ff0000,0x0000ff00,0x000000ff,0xff000000]
    header += [0x401008,0,0,0,0]
    assert len(header) == 31
    payloads = [p.tobytes('raw','BGRA') for p in images]
    data = b'DDS '+struct.pack('<31I',*header)+b''.join(payloads)
    assert Image.open(io.BytesIO(data)).convert('RGBA').tobytes() == im.tobytes()
    return data, [dict(width=p.width,height=p.height,bytes=len(raw),sha256=sha(raw))
                  for p,raw in zip(images,payloads)]


def main():
    global SOURCE, OUT
    import argparse
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--png-dir', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    SOURCE, OUT = args.png_dir.resolve(), args.out.resolve()
    OUT.mkdir(parents=True, exist_ok=False)
    rows=[]
    originals=json.loads(Path(__file__).with_name('source-textures.json').read_text())
    for record in originals['textures']:
        name=record['name']; output=NAMES[name]
        raw=(SOURCE/(name+'.png')).read_bytes()
        assert sha(raw)==record['png_sha256'], name
        original=Image.open(io.BytesIO(raw)).convert('RGBA')
        assert original.size==(64,64)
        im=resize(original,(128,128)); data,mips=dds(im)
        assert len(mips)==8 and mips[-1]['width']==1
        if name.startswith('newspaper'):
            assert im.getchannel('A').getextrema()==(255,255)
        else:
            assert im.getchannel('A').getextrema()==(0,255)
        (OUT/(output+'.dds')).write_bytes(data)
        im.save(OUT/(output+'.png'))
        rows.append(dict(source_name=name, texture_name=output,
                         source_png_sha256=sha(raw), source_dimensions=[64,64],
                         dimensions=list(im.size), d3d_format=21,
                         dds=str(OUT/(output+'.dds')), dds_sha256=sha(data),
                         mip_count=len(mips), mips=mips,
                         alpha_range=list(im.getchannel('A').getextrema())))
    preview=Image.new('RGB',(560,310),(33,37,43)); draw=ImageDraw.Draw(preview)
    for i,r in enumerate(rows):
        im=Image.open(OUT/(r['texture_name']+'.png')).convert('RGBA')
        x=i*140+6
        for yy in range(0,256,16):
            for xx in range(0,128,16):
                draw.rectangle((x+xx,8+yy,x+xx+15,8+yy+15),fill=(95,99,105) if (xx//16+yy//16)%2 else (145,149,154))
        preview.paste(im,(x,8),im)
        draw.text((x,142),r['texture_name'],fill='white')
        draw.text((x,166),'128 x 128',fill='white')
    preview=preview.crop((0,0,560,200));preview.save(OUT/'preview.png')
    evidence=dict(result='PASS', source_txd_sha256=originals['source_sha256'],
                  method='Pillow premultiplied-alpha Lanczos 2x; RGBA8/BGRA DDS; full 8-level mip chain; deterministic native-asset conversion',
                  artwork='Original 2002 pixels; no reconstructed text or generated artwork',
                  physical_size='The WPFL writer retains original IV category mesh coordinates and effect sizes; texture resolution does not control world dimensions.',
                  textures=rows, game_changed=False)
    (OUT/'conversion.json').write_text(json.dumps(evidence,indent=2)+'\n')
    print(json.dumps(dict(result='PASS',textures=len(rows),dds_bytes=sum((OUT/(r['texture_name']+'.dds')).stat().st_size for r in rows))))


if __name__=='__main__':main()
