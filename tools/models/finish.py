"""Wheel-tub clearance and hand-limited vehicle swatches for the XR64 bake."""
import math


def clip(poly,distance):
    """Split a polygon and interpolate its source vertex colours at the cut."""
    outside=[];inside=[]
    a=poly[-1];da=distance(a)
    for b in poly:
        db=distance(b)
        if (da>0)!=(db>0):
            t=da/(da-db)
            p=tuple(x+(y-x)*t for x,y in zip(a,b))
            outside.append(p);inside.append(p)
        if db>0: outside.append(b)
        else: inside.append(b)
        a,da=b,db
    return outside,inside


def wheel_tubs(model):
    # Envelope includes steering sweep and the lowest suspension setting. The
    # ellipsoidal cross section follows the upper tread and preserves the sill.
    cx,cy,ry,rz=.53,.430,.442,.505
    sides=18
    planes=[(math.cos((i+.5)*2*math.pi/sides),math.sin((i+.5)*2*math.pi/sides)) for i in range(sides)]
    for tag,(vertices,faces) in list(model.parts.items()):
        if not faces: continue
        colors=model.colors.get(tag)
        points,output,swatches=[],[],[]
        indices={}
        def add(poly):
            ids=[]
            for p in poly:
                pos=tuple(round(q,6) for q in p[:3])
                rgb=tuple(round(q) for q in p[3:])
                key=pos+rgb
                if key not in indices:
                    indices[key]=len(points);points.append(pos)
                    if colors is not None: swatches.append(rgb)
                ids.append(indices[key])
            for i in range(1,len(ids)-1):
                if len({ids[0],ids[i],ids[i+1]})==3:output.append((ids[0],ids[i],ids[i+1]))
        for tri in faces:
            poly=[tuple(vertices[i])+(tuple(colors[i]) if colors is not None else ()) for i in tri]
            work=[poly]
            for z0 in (-1.30,1.30):
                for sign in (-1,1):
                    next_polys=[]
                    for piece in work:
                        if (min(abs(p[2]-z0) for p in piece)>rz and
                            (max(p[2] for p in piece)<z0 or min(p[2] for p in piece)>z0)) or min(p[1] for p in piece)>cy+ry or max(sign*p[0] for p in piece)<cx:
                            next_polys.append(piece);continue
                        bounds=[lambda p:cx-sign*p[0]]
                        bounds.extend(lambda p,co=co,si=si:(p[1]-cy)*co/ry+(p[2]-z0)*si/rz-1 for co,si in planes)
                        # If one plane excludes the whole polygon, preserve it
                        # intact to avoid inserting unnecessary coplanar seams.
                        if any(all(fn(p)>=0 for p in piece) for fn in bounds):
                            next_polys.append(piece);continue
                        inside=piece
                        for fn in bounds:
                            out,inside=clip(inside,fn)
                            if len(out)>=3:next_polys.append(out)
                            if len(inside)<3:break
                    work=next_polys
            for piece in work:add(piece)
        if output:
            model.parts[tag]=(points,output)
            if colors is not None:model.colors[tag]=swatches
        else:
            del model.parts[tag]
            model.colors.pop(tag,None)
    # Recessed tub backs keep light from showing through a carved arch.
    for sign in (-1,1):
        for z0 in (-1.30,1.30):
            vs=[(sign*(cx-.008),cy,z0)]
            for i in range(sides):
                a=2*math.pi*i/sides
                vs.append((sign*(cx-.008),max(.17,cy+ry*math.cos(a)),z0+rz*math.sin(a)))
            faces=[(0,i+1,(i+1)%sides+1) for i in range(sides)]
            if sign<0: faces=[tuple(reversed(f)) for f in faces]
            model.add('common__rubber__archliner',vs,faces)


def swatch(material,color,p,roof):
    """Keep paint, rubber, optics and glass in the same dusk-light value range."""
    x,y,z=p
    r,g,b=color
    if material in ('paint','bakedpaint'):
        # The donor paint carries panel seams. A common neutral value range lets
        # the same service-park livery work on the FBX, OBJ and Forma panels.
        value=.75*(r+g+b)/3+53
        value+=8*min(1,y/max(roof,.1))-5
        v=max(106,min(247,round(value/5)*5))
        return (v,v,v)
    glass=(material in ('glass','glassline') or
           (material=='bakedfinish' and b>r+6 and g>r+3 and .47*roof<y and -.92<z/2.5<.64))
    if glass:
        t=min(1,max(0,(y/roof-.45)/.55))
        horizon=max(0,1-abs(t-.61-.035*z)*5)
        light=(r+g+b)/3
        return tuple(min(218,round((base+t*sky+horizon*reflection+.14*light)/5)*5)
                     for base,sky,reflection in ((18,47,9),(31,61,14),(40,71,18)))
    # Asset-local colours remain recognizable; the 5-bit palette survives the
    # Gouraud pass without imposing a high-frequency texture on tiny parts.
    return tuple(round(max(12,min(246,c))/8)*8 for c in color)
