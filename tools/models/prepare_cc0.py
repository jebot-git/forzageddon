#!/usr/bin/env python3
"""Refresh the normalized, debranded CC0 body sources used by generate_models.py."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile

from PIL import Image

HERE = Path(__file__).resolve().parent
SOURCES = {
    'StreetCarEdited.zip':'fe7f2234b5c015797c71f2d8ca8a4a6bafee7f167b6461ca442bfc82bb483b59',
    'car_0.zip':'8ad9f179da0401bdbfcc0901cf7b320fd46bbd2f0ce524c8ef6080cb01f0b54c',
}


def archive(name, cache):
    path = cache/name
    if not path.exists():
        path.write_bytes(urlopen('https://opengameart.org/sites/default/files/'+name,timeout=60).read())
    if hashlib.sha256(path.read_bytes()).hexdigest()!=SOURCES[name]:
        raise ValueError(f'Unexpected checksum for {name}')
    return ZipFile(path)


def corrado(text):
    xyz,uv,triangles=[],[],[]
    group=''
    for line in text.splitlines():
        a=line.split()
        if not a:
            continue
        if a[0]=='v':
            along,height,across=map(float,a[1:4])
            xyz.append(((across-42.3324)*.01122,(height-27.9)*.0103+.377,-(along-11.544)*.01136))
        elif a[0]=='vt':
            uv.append(tuple(map(float,a[1:3])))
        elif a[0]=='g':
            group=a[1] if len(a)>1 else ''
        elif a[0]=='f' and group=='Line02':
            poly=[]
            for corner in a[1:]:
                v,t,*_=corner.split('/')
                poly.append((*xyz[int(v)-1],*uv[int(t)-1]))
            for i in range(1,len(poly)-1):
                triangles.append([poly[0],poly[i],poly[i+1]])
    return triangles


def midpoint(a,b):
    return tuple((x+y)*.5 for x,y in zip(a,b))


def split(t):
    a,b,c=t
    ab,bc,ca=midpoint(a,b),midpoint(b,c),midpoint(c,a)
    return ((a,ab,ca),(ab,b,bc),(ca,bc,c),(ab,bc,ca))


def finish(body,p,c):
    x,y,z=p[:3]
    r,g,b=c
    hi,lo=max(c),min(c)
    # Strip sponsor artwork and photographic window backgrounds before the new
    # fitted glass, lights and trim go on. Retain the donor paint's broad tonal
    # variation without baking emblems into a user-selected livery.
    if y<.31 and (abs(x)>.70 or abs(z)>1.65):
        value=round(34+.08*hi)
        return 'bakedfinish',(value,value+3,value+5)
    if body=='coupe':
        value=round(217+.12*(r if r>g*1.25 else 150))
    else:
        value=round(212+24*max(0,min(1,y/1.45))+.046*hi)
    return 'bakedpaint',(value,value,value)


def bake(body,triangles,atlas):
    image=atlas.convert('RGB')
    # A small area average removes lettering while preserving seams and lenses.
    image.thumbnail((512,512),Image.Resampling.LANCZOS)
    px=image.load()
    def sample(p):
        u,v=p[3:]
        # The Corradon donor deliberately uses repeated UV tiles outside 0..1.
        u,v=u%1,v%1
        return px[round(u*(image.width-1)),round((1-v)*(image.height-1))]
    groups={}
    indices={}
    for source in triangles:
        # The fixed split keeps each shared edge continuous through crush poses.
        for triangle in split(source):
            center=tuple(sum(p[i] for p in triangle)/3 for i in range(5))
            material,base=finish(body,center,sample(center))
            points,faces=groups.setdefault(material,([],[]))
            lookup=indices.setdefault(material,{})
            face=[]
            for vertex in triangle:
                inner=tuple(.91*a+.09*b for a,b in zip(vertex,center))
                kind,rgb=finish(body,inner,sample(inner))
                if kind!=material: rgb=base
                point=tuple(round(c,5) for c in vertex[:3])+rgb
                if point not in lookup:
                    lookup[point]=len(points)
                    points.append(point)
                face.append(lookup[point])
            if len(set(face))==3:
                faces.append(face)
    output=HERE/(body+'.cc0.json.gz')
    data=json.dumps(groups,separators=(',',':')).encode()
    output.write_bytes(gzip.compress(data,compresslevel=9,mtime=0))
    print(body,len(triangles),'source triangles,',sum(len(v[1]) for v in groups.values()),'shipped body triangles')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archives',type=Path,help='Directory containing the two original OpenGameArt ZIPs')
    parser.add_argument('--blender',default='blender')
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as temp:
        work=Path(temp)
        cache=args.archives or work
        with archive('StreetCarEdited.zip',cache) as pack:
            fbx=work/'hatch.fbx'
            fbx.write_bytes(pack.read('StreetCarEdited.fbx'))
            mesh=work/'hatch.json'
            subprocess.run([args.blender,'-b','-P',str(HERE/'read_body_fbx.py'),'--',str(fbx),str(mesh)],check=True)
            with pack.open('DeltaTexture 1.png') as tex:
                bake('rally',json.loads(mesh.read_text()),Image.open(tex))
        with archive('car_0.zip',cache) as pack:
            with pack.open('corradon.png') as tex:
                bake('coupe',corrado(pack.read('car.obj').decode()),Image.open(tex))
