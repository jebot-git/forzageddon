#!/usr/bin/env python3
"""Refresh the seven PSX bodies and three FBX bodies from verified CC0 originals."""
from collections import defaultdict
import argparse
import gzip
import io
import json
from pathlib import Path
import subprocess
import tarfile
import tempfile
from PIL import Image
from prepare_cc0 import HERE, SOURCES, archive, split

PSX='psx_style_cars_by_ggbot_august2023.zip'
UAZ='uaz-452_onlymodelandtex.zip'
JEEP='soviet_military_off-road_vehicle_0.zip'
GT='FreeCoupeCar_1.zip'
SOURCES.update({
    PSX:'db67b0b0fbaa02454a5d000dc9ec1cc53f360e8f41ab44f3fb1c7e8f71e699e4',
    UAZ:'adc0e41d50198f64b44c3a3c1266f478e444aed88c205ae4e0b12f6ee4b146b0',
    JEEP:'dacdf296d41ea9f755176934eb0af454404d57391b2ef5bbfc85f07971c83080',
    GT:'0fdf724a20c4682ee6e1e1b3dbce6604af40b30b270bce5727211474ac68e033',
})
PSX_CARS=(
    ('larch',1,'Car','car','car_blue'),('meridian',2,'Car2','car2','car2_red'),
    ('pika',3,'Car3','car3','car3_yellow'),('kestrel',4,'Car4','car4','car4_lightorange'),
    ('union',5,'Car5_Police','car5_police','car5_green'),('brass',7,'Car7','car7','car7_green'),
    ('parcel',8,'Car8','Car8','Car8_purple'),
)


def read_obj(source):
    vertices,uv,faces=[],[],[]
    for line in source.decode().splitlines():
        a=line.split()
        if not a: continue
        if a[0]=='v': vertices.append(tuple(round(float(i),5) for i in a[1:4]))
        if a[0]=='vt': uv.append(tuple(map(float,a[1:3])))
        if a[0]=='f': faces.append([tuple(int(i)-1 for i in v.split('/')[:2]) for v in a[1:]])
    # The donor wheels are four unlabelled but disconnected mesh islands.
    edges=defaultdict(set)
    for face in faces:
        points=[vertices[i] for i,t in face]
        for a,b in zip(points,points[1:]+points[:1]):
            edges[a].add(b)
            edges[b].add(a)
    wheel=set()
    centers=[]
    while edges:
        pending=[next(iter(edges))]
        island=set()
        while pending:
            p=pending.pop()
            if p not in island:
                island.add(p)
                pending.extend(edges.pop(p))
        if min(p[1] for p in island)<.01 and len(island)==16:
            wheel.update(island)
            centers.append(tuple((min(p[i] for p in island)+max(p[i] for p in island))*.5 for i in range(3)))
    if len(centers)!=4: raise ValueError(f'Cannot identify four wheels: {centers}')
    z0=sum(c[2] for c in centers)/4
    y0=min(p[1] for p in wheel)
    sx=.895/(sum(abs(c[0]) for c in centers)/4)
    sz=2.60/(max(c[2] for c in centers)-min(c[2] for c in centers))
    # Preserve the body's visual proportions; the mounted rims use a common pivot.
    for face in faces:
        pts=[]
        if vertices[face[0][0]] in wheel: continue
        for i,t in face:
            x,y,z=vertices[i]
            pts.append((x*sx,(y-y0)*sx,(z-z0)*sz,*uv[t]))
        for i in range(1,len(pts)-1): yield '',(pts[0],pts[i],pts[i+1])


def atlas(data):
    image=Image.open(io.BytesIO(data)).convert('RGB')
    # UVs may touch an atlas border. Clamp 1.0 to its last texel.
    return lambda v:image.getpixel((round(min(1,max(0,v[3]))*(image.width-1)),
                                    round((1-min(1,max(0,v[4])))*(image.height-1))))


def atlas_body(kind,triangles,base,alternative,resolution):
    # Clip the source UV triangles against flat-colour atlas regions. This keeps
    # window, grille and lamp boundaries sharp with XR64's vertex-colour shader.
    def image(data):
        return Image.open(io.BytesIO(data)).convert('RGB').resize((resolution,resolution),Image.Resampling.BOX)
    src,alt=image(base),image(alternative)
    colors=src.quantize(colors=20)
    palette=colors.getpalette()
    cells={}
    for y in range(resolution):
        for x in range(resolution):
            rgb=src.getpixel((x,y)); diff=alt.getpixel((x,y))
            if sum(abs(a-b) for a,b in zip(rgb,diff))>18:
                light=round(174+max(rgb)*.21)
                level=round(light/16)*16
                cells[(x,y)]=('bakedpaint',(level,)*3)
            else:
                i=colors.getpixel((x,y))*3
                r,g,b=palette[i:i+3]
                sr,sg,sb=rgb
                # Preserve small signal lenses and headlamp highlights before
                # the body-dominated median palette maps them to grey metal.
                if sr>64 and sr>1.55*sg and sr>1.5*sb:
                    r,g,b=(max(148,sr),min(66,sg),min(61,sb))
                elif sr>96 and sr>1.17*sg and sg>1.65*sb:
                    r,g,b=(max(174,sr),max(92,sg),min(68,sb))
                elif min(rgb)>144 and max(rgb)-min(rgb)<25:
                    r,g,b=(max(169,sr),max(175,sg),max(176,sb))
                if max(r,g,b)<61:
                    # Make the original dark green/black glass readable in dusk.
                    lum=(r+g+b)/3
                    r,g,b=(round(22+.58*lum),round(32+.83*lum),round(40+.95*lum))
                cells[(x,y)]=('bakedfinish',(r,g,b))
    rects=[]
    for y in range(resolution):
        for x in range(resolution):
            key=cells.get((x,y))
            if key is None: continue
            right=x+1
            while cells.get((right,y))==key: right+=1
            top=y+1
            while top<resolution and all(cells.get((i,top))==key for i in range(x,right)): top+=1
            for j in range(y,top):
                for i in range(x,right): del cells[(i,j)]
            rects.append((x/resolution,1-top/resolution,right/resolution,1-y/resolution,*key))
    points,faces,indices={},{},{}
    def record(mat,color,poly):
        vs=points.setdefault(mat,[]);fs=faces.setdefault(mat,[]);lookup=indices.setdefault(mat,{})
        idx=[]
        for p in poly:
            key=tuple(round(q,5) for q in p[:3])+color
            if key not in lookup: lookup[key]=len(vs);vs.append(key)
            idx.append(lookup[key])
        for i in range(1,len(idx)-1):
            t=(idx[0],idx[i],idx[i+1])
            if len(set(t))==3: fs.append(t)
    def clip(poly,axis,at,sign):
        result=[]
        a=poly[-1]; av=(a[axis]-at)*sign
        for b in poly:
            bv=(b[axis]-at)*sign
            if (av>=0)!=(bv>=0):
                t=av/(av-bv)
                result.append(tuple(p+t*(q-p) for p,q in zip(a,b)))
            if bv>=0: result.append(b)
            a,av=b,bv
        return result
    for _,tri in triangles:
        tri=[tuple(p[:3])+(min(.9999999,max(.0000001,p[3])),min(.9999999,max(.0000001,p[4]))) for p in tri]
        l,r=min(p[3] for p in tri),max(p[3] for p in tri)
        b,t=min(p[4] for p in tri),max(p[4] for p in tri)
        for x0,y0,x1,y1,mat,color in rects:
            if x0>r or y0>t or x1<l or y1<b: continue
            poly=tri
            for axis,at,sign in ((3,x0,1),(3,x1,-1),(4,y0,1),(4,y1,-1)):
                poly=clip(poly,axis,at,sign)
                if len(poly)<3: break
            if len(poly)>=3: record(mat,color,poly)
    store(kind,points,faces)


def store(kind,points,faces):
    if 'bakedpaint' not in faces: raise ValueError('Body has no changeable livery: '+kind)
    data={name:(points[name],fs) for name,fs in faces.items()}
    (HERE/(kind+'.cc0.json.gz')).write_bytes(gzip.compress(json.dumps(data,separators=(',',':')).encode(),mtime=0))
    print(kind,sum(len(f) for f in faces.values()),'triangles')


def scout_soft_top(triangles):
    # The donor has a hardtop. Cut the roof and rear glazing at the beltline
    # while retaining the complete windshield, side mirrors and rear spare.
    def clip(poly,axis,at,sign):
        result=[];a=poly[-1];ap=(a[axis]-at)*sign
        for b in poly:
            bp=(b[axis]-at)*sign
            if (ap>=0)!=(bp>=0):
                t=ap/(ap-bp)
                result.append(tuple(x+(y-x)*t for x,y in zip(a,b)))
            if bp>=0: result.append(b)
            a,ap=b,bp
        return result
    for material,tri in triangles:
        if material not in ('soviet military vehicle paint','black plastic','fake glass'):
            yield material,tri
            continue
        low=clip(tri,1,1.39,-1)
        high=clip(tri,1,1.39,1)
        front=clip(high,2,.22,1) if high else []
        for poly in (low,front):
            for i in range(1,len(poly)-1): yield material,(poly[0],poly[i],poly[i+1])


def bake(kind,triangles,tex=None,variant=None,depth=2):
    points,faces,indices={},{},{}
    metals={'glow orange':(226,129,53),'glow red':(201,42,38),'glow yellow':(234,216,150),
            'black plastic':(42,49,51),'mirror':(146,173,187),'wheel rubber':(45,48,50),
            'soviet military black metal':(58,62,60),'fake glass':(71,108,124),'metal bare':(141,145,143)}
    def surface(material,p):
        if kind=='tundra':
            return (False,metals[material]) if material in metals else (True,(214,214,214))
        rgb=tex(p)
        if variant:
            mask=sum(abs(a-b) for a,b in zip(rgb,variant(p)))>26
        else:
            # This donor places painted panels in the dark swatch and uses
            # saturated accent swatches for the glass. Rebuild neutral glazing.
            x,y,z=p[:3]
            canopy=y>.86 and abs(x)<.98 and -.99<z<.92
            if canopy and max(rgb)-min(rgb)>30:
                return False,(53,84,100)
            mask=material=='CarMat' and max(rgb)<171 and max(rgb)-min(rgb)<48 and y>.30
            if material=='Lights': return False,(206,217,211) if z>0 else (193,51,45)
            if not mask and max(rgb)-min(rgb)>65: return False,(75,82,88)
        if mask:
            lum=round(124+max(rgb)*.49)
            return True,(lum,lum,lum)
        return False,rgb
    for material,tri in triangles:
        tiles=[tri]
        for n in range(depth): tiles=[sub for tile in tiles for sub in split(tile)]
        for t in tiles:
            center=[sum(p[i] for p in t)/3 for i in range(5)]
            mask,color=surface(material,center)
            group='bakedpaint' if mask else 'bakedfinish'
            vs=points.setdefault(group,[]); fs=faces.setdefault(group,[])
            lookup=indices.setdefault(group,{})
            f=[]
            for p in t:
                near=[.84*a+.16*b for a,b in zip(p,center)]
                same,c=surface(material,near)
                key=tuple(round(i,5) for i in p[:3])+tuple(c if same==mask else color)
                if key not in lookup: lookup[key]=len(vs); vs.append(key)
                f.append(lookup[key])
            if len(set(f))==3: fs.append(f)
    store(kind,points,faces)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--archives',type=Path)
    parser.add_argument('--blender',default='blender')
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        work=Path(tmp)
        cache=args.archives or work
        with archive(PSX,cache) as pack:
            for name,index,obj,base,alternative in PSX_CARS:
                folder=f'Car {index:02}/'
                atlas_body(name,read_obj(pack.read(folder+obj+'.obj')),pack.read(folder+base+'.png'),
                           pack.read(folder+alternative+'.png'),64)
        for name,zipname in [('nomad',UAZ),('tundra',JEEP),('solstice',GT)]:
            tex=var=None
            with archive(zipname,cache) as pack:
                if name=='nomad':
                    fbx=pack.read('uaz_452.fbx')
                    tex,var=pack.read('UazTex.png'),pack.read('UazTexOrange.png')
                elif name=='tundra': fbx=pack.read('soviet military off-road vehicle.fbx')
                else:
                    with tarfile.open(fileobj=io.BytesIO(pack.read('FreeCoupeCar.unitypackage'))) as unity:
                        for member in unity.getnames():
                            if member.endswith('/pathname'):
                                filename=unity.extractfile(member).read().decode().strip()
                                obj=member.removesuffix('pathname')+'asset'
                                if filename.endswith('Car.fbx'): fbx=unity.extractfile(obj).read()
                                if filename.endswith('CarTexture.png'): tex=atlas(unity.extractfile(obj).read())
            source=work/(name+'.fbx'); output=work/(name+'.json')
            source.write_bytes(fbx)
            subprocess.run([args.blender,'-b','-P',str(HERE/'read_roster_fbx.py'),'--',name,str(source),str(output)],check=True)
            triangles=json.loads(output.read_text())
            if name=='nomad': atlas_body(name,triangles,tex,var,64)
            elif name=='tundra': bake(name,scout_soft_top(triangles),depth=0)
            else: bake(name,triangles,tex,var,depth=1)


if __name__=='__main__': main()
