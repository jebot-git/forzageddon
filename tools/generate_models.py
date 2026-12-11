#!/usr/bin/env python3
"""Bake licensed vehicle bodies and original Forma MCP coachwork into XR64 MD3s. Requires Python 3 and node/npx."""
import argparse
import gzip
import json
import math
from models import coachwork,fitment,finish
from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / 'assets'
SOURCES = ROOT / 'tools' / 'models'
VERSION = '0.4.6'


class Forma:
    """Line-delimited MCP JSON-RPC client. Each scene is evaluated by the pinned server."""
    def __init__(self, executable):
        command = [executable] if executable else ['npx', '-y', '-p', f'forma-3d@{VERSION}', 'forma-3d-mcp']
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.seq = 0
        result = self.request('initialize', {'protocolVersion': '2024-11-05', 'capabilities': {},
                              'clientInfo': {'name':'Forzageddon MD3 baker','version':'1.0'}})
        if result['serverInfo']['version'] != VERSION:
            raise RuntimeError(f'Expected Forma MCP {VERSION}, got {result["serverInfo"]}')
        self.send({'method':'notifications/initialized'})

    def send(self, message):
        self.process.stdin.write(json.dumps({'jsonrpc':'2.0', **message})+'\n')
        self.process.stdin.flush()

    def request(self, method, params):
        self.seq += 1
        self.send({'id':self.seq, 'method':method, 'params':params})
        response = json.loads(self.process.stdout.readline())
        if 'error' in response:
            raise RuntimeError(response['error'])
        return response['result']

    def tool(self, name, args):
        result = self.request('tools/call', {'name':name, 'arguments':args})
        if result.get('isError'):
            raise RuntimeError(result['content'])

    def mesh(self, code, target):
        self.tool('tx', {'action':'reset'})
        self.tool('eval', {'code':code, 'scene':True, 'out':[str(target)]})
        return read_scene(target)

    def close(self):
        self.process.stdin.close()
        if self.process.wait():
            raise RuntimeError('Forma MCP exited unsuccessfully')


class Model:
    def __init__(self):
        self.parts = {}
        self.colors = {}

    def add(self, name, vertices, triangles):
        vs, fs = self.parts.setdefault(name, ([], []))
        offset = len(vs)
        vs.extend(vertices)
        fs.extend(tuple(offset + i for i in t) for t in triangles)


def read_scene(path):
    data = path.read_bytes()
    json_bytes = struct.unpack_from('<I',data,12)[0]
    scene = json.loads(data[20:20+json_bytes])
    blob = memoryview(data)[28+json_bytes:]
    def accessor(index):
        a = scene['accessors'][index]
        view = scene['bufferViews'][a['bufferView']]
        fmt = {5123:'H',5125:'I',5126:'f'}[a['componentType']]
        size = {'VEC3':3,'SCALAR':1}[a['type']]
        record = struct.Struct('<'+fmt*size)
        offset = view.get('byteOffset',0)+a.get('byteOffset',0)
        stride = view.get('byteStride',record.size)
        return [record.unpack_from(blob,offset+i*stride) for i in range(a['count'])]
    parts = Model()
    for node in scene['nodes']:
        if 'mesh' not in node:
            continue
        def world(p):
            x,y,z=p
            if 'matrix' in node:
                m=node['matrix']
                return tuple(m[i]*x+m[4+i]*y+m[8+i]*z+m[12+i] for i in range(3))
            sx,sy,sz=node.get('scale',(1,1,1))
            x,y,z=x*sx,y*sy,z*sz
            qx,qy,qz,qw=node.get('rotation',(0,0,0,1))
            tx,ty,tz=2*(qy*z-qz*y),2*(qz*x-qx*z),2*(qx*y-qy*x)
            dx,dy,dz=node.get('translation',(0,0,0))
            return (dx+x+qw*tx+qy*tz-qz*ty,dy+y+qw*ty+qz*tx-qx*tz,dz+z+qw*tz+qx*ty-qy*tx)
        for primitive in scene['meshes'][node['mesh']]['primitives']:
            # Forma converts its native XYZ to glTF X,Z,-Y on export.
            vertices = [(x,-z,y) for x,y,z in map(world,accessor(primitive['attributes']['POSITION']))]
            indices = [i[0] for i in accessor(primitive['indices'])]
            faces = [indices[i:i+3] for i in range(0,len(indices),3)]
            parts.add(node['name'],vertices,faces)
    return parts


def pipe(name,shape,pos):
    return f'{name} = {shape} | move({pos[0]:.5f},{pos[1]:.5f},{pos[2]:.5f})'


def box(name,pos,size,bevel=0,rotation=None):
    expr = 'box('+','.join(str(v) for v in size)+')'
    if bevel:
        expr += f' | bevel(vertical,{bevel})'
    if rotation:
        expr += ' | rot('+','.join(str(v) for v in rotation)+')'
    return pipe(name,expr,pos)


def cylinder(name,pos,radius,length,axis,segments):
    return pipe(name,f'cyl({radius},{length},segs={segments},axis={axis})',pos)


def running_gear(style):
    """Four interchangeable wheel families use one set of steering pivots."""
    code=[]
    for side in (-1,1):
        for end,z in [('f',1.30),('r',-1.30)]:
            label=('l' if side<0 else 'r')+end
            for kit,radius,rim,spokes in [('tarmac',.377,.271,5),('gravel',.401,.224,4),('raid',.448,.236,3)]:
                # A turned tyre profile has rounded sidewalls and separate rim lips.
                profile=f'revolve([(0.0,-0.143),({radius-.063:.4f},-0.143),({radius-.014:.4f},-0.120),({radius},-0.096),({radius},0.096),({radius-.014:.4f},0.120),({radius-.063:.4f},0.143),(0.0,0.143)],segs=20) | rot(0,90,0)'
                code.append(pipe(f'{kit}__rubber__tyre_{label}',profile,(side*.895,radius,z)))
                code.append(cylinder(f'{kit}__alloy__lip_{label}',(side*1.038,radius,z),rim,.018,'x',16))
                code.append(cylinder(f'{kit}__graphite__dish_{label}',(side*1.052,radius,z),rim*.89,.013,'x',16))
                steel=style in ('steel','classic','fan')
                if steel:
                    face='alloy' if style!='classic' else 'bronze'
                    code.append(cylinder(f'{kit}__{face}__hub_plate{label}',(side*1.065,radius,z),rim*.78,.013,'x',16))
                    slots=6 if style!='fan' else 9
                    for spoke in range(slots):
                        angle=2*math.pi*spoke/slots
                        a=radius+math.cos(angle)*rim*.585; b=z+math.sin(angle)*rim*.585
                        if style=='fan':
                            code.append(box(f'{kit}__graphite__spoke_{label}{spoke}',(side*1.076,a,b),
                                            (.012,.026,rim*.44),.005,(math.degrees(angle)+31,0,0)))
                        else:
                            code.append(cylinder(f'{kit}__graphite__hub_slot{label}{spoke}',(side*1.076,a,b),
                                                 rim*(.116 if style=='steel' else .082),.012,'x',8))
                else:
                    spoke_count=5 if kit=='tarmac' else (4 if kit=='gravel' else 3)
                    for spoke in range(spoke_count):
                        angle=math.pi*spoke/spoke_count
                        material={'tarmac':'alloy','gravel':'ivory','raid':'bronze'}[kit]
                        offsets=(-.028,.028) if style=='split' and kit=='tarmac' else (0,)
                        for j,offset in enumerate(offsets):
                            code.append(box(f'{kit}__{material}__spoke_{label}{spoke}_{j}',
                                (side*1.065,radius+offset*math.cos(angle),z+offset*math.sin(angle)),
                                (.016,.026 if len(offsets)>1 else .043,rim*1.69),.006,
                                (math.degrees(angle),0,0)))
                code.append(cylinder(f'{kit}__alloy__hub_{label}',(side*1.089,radius,z),rim*.24,.016,'x',10))
                if kit!='tarmac':
                    tread=8 if kit=='gravel' else 12
                    for k in range(tread):
                        a=2*math.pi*k/tread
                        code.append(box(f'{kit}__tread__lug_{label}{k}',
                            (side*.895,radius+(radius-.016)*math.cos(a),z+(radius-.016)*math.sin(a)),
                            (.230,.04,.063 if kit=='gravel' else .083),rotation=(360*k/tread,0,0)))
                    code.append(box(f'{kit}__flap__mudflap_{label}',(side*.899,.300,z-.535),
                                    (.275,.32,.052),rotation=(-9,0,0)))
    return '\n'.join(code)


def donor_body(name):
    """Read the checked-in geometry/colour bake and add conforming race decals."""
    groups=json.loads(gzip.decompress((SOURCES/(name+'.cc0.json.gz')).read_bytes()))
    model=Model()
    for material,(vertices,faces) in groups.items():
        part='common__'+material+'__body'
        model.add(part,[v[:3] for v in vertices],faces)
        model.colors[part]=[v[3:] for v in vertices]

    if name not in ('rally','coupe'):
        return model
    triangles=[tuple(vs[i] for i in tri) for vs,fs in model.parts.values() for tri in fs]
    bins={}
    for axis,(ai,bi) in enumerate(((1,2),(0,2),(0,1))):
        for tri in triangles:
            for i in range(math.floor(min(v[ai] for v in tri)*8),math.floor(max(v[ai] for v in tri)*8)+1):
                for j in range(math.floor(min(v[bi] for v in tri)*8),math.floor(max(v[bi] for v in tri)*8)+1):
                    bins.setdefault((axis,i,j),[]).append(tri)
    def sample(axis,u,v,side):
        # Raycast a shallow decal onto the outside of the original donor skin.
        ai,bi=((1,2),(0,2),(0,1))[axis]
        hits=[]
        for a,b,c in bins.get((axis,math.floor(u*8),math.floor(v*8)),()):
            ux,uy=b[ai]-a[ai],b[bi]-a[bi]
            vx,vy=c[ai]-a[ai],c[bi]-a[bi]
            det=ux*vy-uy*vx
            if abs(det)<1e-8: continue
            x,y=u-a[ai],v-a[bi]
            w0,w1=(x*vy-y*vx)/det,(ux*y-uy*x)/det
            if w0>=-.00001 and w1>=-.00001 and w0+w1<=1.00001:
                hits.append(a[axis]+w0*(b[axis]-a[axis])+w1*(c[axis]-a[axis]))
        return (max(hits) if side>0 else min(hits)) if hits else None

    def coating(node,axis,side,quad,offset,shade=None):
        # Clip against the actual donor facets. A sampled grid can interpolate
        # through a door crease or bridge two folds and flicker in VR.
        ui,vi=((1,2),(0,2),(0,1))[axis]
        outline=[quad[0],quad[1],quad[3],quad[2]]
        area=sum(a[0]*b[1]-b[0]*a[1] for a,b in zip(outline,outline[1:]+outline[:1]))
        direction=1 if area>0 else -1
        low_u,high_u=min(p[0] for p in quad),max(p[0] for p in quad)
        low_v,high_v=min(p[1] for p in quad),max(p[1] for p in quad)
        cells={}
        for i in range(math.floor(low_u*8),math.floor(high_u*8)+1):
            for j in range(math.floor(low_v*8),math.floor(high_v*8)+1):
                for tri in bins.get((axis,i,j),()):cells[id(tri)]=tri
        vertices=[];faces=[];colors=[]
        for tri in cells.values():
            poly=tri
            for a,b in zip(outline,outline[1:]+outline[:1]):
                def distance(p):
                    return direction*((b[0]-a[0])*(p[vi]-a[1])-(b[1]-a[1])*(p[ui]-a[0]))
                poly,_=finish.clip(poly,distance)
                if len(poly)<3:break
            if len(poly)<3:continue
            u,v,depth=(sum(p[i] for p in poly)/len(poly) for i in (ui,vi,axis))
            top=sample(axis,u,v,side)
            if top is None or abs(top-depth)>.002:continue
            first=len(vertices)
            for p in poly:
                pos=list(p);pos[axis]+=side*offset
                vertices.append(tuple(pos))
                if shade:colors.append(shade((p[ui]-low_u)/(high_u-low_u),(p[vi]-low_v)/(high_v-low_v)))
            for i in range(1,len(poly)-1):faces.append((first,first+i,first+i+1))
        if faces:
            model.add(node,vertices,faces)
            if shade:model.colors.setdefault(node,[]).extend(colors)

    def decal(node,axis,u0,u1,z0,z1,side,offset,steps):
        coating(node,axis,side,[(u0,z0),(u1,z0),(u0,z1),(u1,z1)],offset)
    for side in (-1,1):
        label='l' if side<0 else 'r'
        for kit in ('sport','works'):
            decal(f'{kit}__ivory__roundel{label}',0,.63,.90,-.49,-.10,side,.007,4)
            decal(f'{kit}__graphite__one{label}',0,.68,.85,-.44,-.402,side,.014,2)
            decal(f'{kit}__graphite__sevenbar{label}',0,.818,.85,-.35,-.18,side,.014,3)
            decal(f'{kit}__graphite__sevenleg{label}',0,.68,.85,-.222,-.187,side,.015,2)
        decal(f'works__ivory__sillflash{label}',0,.48,.54,-.74,.65,side,.006,8)
    for i,(l,r) in enumerate(((-.39,-.25),(-.21,-.16))):
        for z0,z1 in ((1.06,1.79),(-1.01,-.16)):
            decal(f'works__ivory__flash{i}',1,l,r,z0,z1,1,.006,7)
    # Fit the glass and lenses to the donor mesh. The paired meshes follow the
    # actual roof curvature, with a slim dark outer seal on a lower offset.
    hatch=name=='rally'
    def patch(label,axis,side,quad,offset,columns,rows,shade):
        coating('common__bakedfinish__'+label,axis,side,quad,offset,shade)
    seal=lambda u,t:(32,39,42)
    def glass(u,t):
        sky=.22+.45*t+.12*u
        reflection=max(0,1-abs(t-.57-.22*u)*6)*.18
        return tuple(round(a+(sky+reflection)*b) for a,b in ((17,79),(32,100),(41,107)))
    def panel(label,axis,side,q):
        # Derive the inner profile by a small parametric inset to expose the seal.
        a,b,c,d=q
        def inside(u,t):
            return tuple((1-t)*((1-u)*a[i]+u*b[i])+t*((1-u)*c[i]+u*d[i]) for i in (0,1))
        inset=[inside(u,t) for u,t in ((.022,.052),(.978,.052),(.022,.948),(.978,.948))]
        patch(label+'trim',axis,side,q,.011,7,5,seal)
        patch(label+'pane',axis,side,inset,.022,7,5,glass)
    # First coordinate for roof/front glass is lateral, second longitudinal.
    fb,ft=(.813,.275) if hatch else (.797,.052)
    rb,rt=(-1.825,-1.152) if hatch else (-1.71,-.848)
    panel('windshield',1,1,[(-.771,fb),(.771,fb),(-.604,ft),(.604,ft)])
    panel('backlight',1,1,[(-.744,rb),(.744,rb),(-.606,rt),(.606,rt)])
    for side in (-1,1):
        suffix='l' if side<0 else 'r'
        if hatch:
            windows=[[(1.026,-.49),(1.025,.765),(1.456,-.49),(1.425,.251)],
                     [(1.029,-1.60),(1.026,-.56),(1.428,-1.05),(1.455,-.56)]]
        else:
            windows=[[ (.979,-.49),(.970,.72),(1.353,-.48),(1.333,.084)],
                     [(1.017,-1.51),(.982,-.58),(1.265,-1.13),(1.355,-.58)]]
        for i,q in enumerate(windows): panel(suffix+str(i),0,side,q)
    def rectangle(label,side,x0,x1,y0,y1,color,offset=.025):
        patch(label,2,side,[(x0,y0),(x1,y0),(x0,y1),(x1,y1)],offset,5,3,
              lambda u,t:tuple(round(v*(.78+.22*t)) for v in color))
    for sign,tag in [(-1,'l'),(1,'r')]:
        x0,x1=sorted((sign*.46,sign*.84))
        if hatch:
            for i,x in enumerate((sign*.55,sign*.77)):
                # Recessed dual headlamps in the rally nose.
                rectangle('headrim'+tag+str(i),1,x-.085,x+.085,.713,.871,(36,40,41),.035)
                rectangle('headlamp'+tag+str(i),1,x-.067,x+.067,.730,.852,(226,222,193),.046)
        else:
            rectangle('front_trim'+tag,1,x0,x1,.605,.765,(31,39,45))
            rectangle('front_lens'+tag,1,x0+.015,x1-.015,.624,.750,(200,211,205),.033)
            a,b=sorted((sign*.777,sign*.829))
            rectangle('turn'+tag,1,a,b,.624,.73,(238,164,68),.044)
        rectangle('rear_trim'+tag,-1,x0,x1,.68,.886,(37,39,42))
        rectangle('tail'+tag,-1,x0+.015,x1-.015,.706,.865,(213,44,45),.039)
        rectangle('tail_split'+tag,-1,x0+.013,x1-.012,.764,.779,(86,41,43),.048)
    rectangle('grille',1,-.402,.402,.585,.754,(31,38,43))
    for i in range(3): rectangle('grillebar'+str(i),1,-.38,.38,.609+i*.04,.617+i*.04,(105,114,115),.036)
    rectangle('rearplate',-1,-.233,.233,.594,.698,(225,203,152))
    rectangle('plateglyphs',-1,-.089,.091,.630,.650,(72,74,68),.038)
    return model


def collect(model, transform, group):
    output = Model()
    for node,(vs,fs) in model.parts.items():
        name = group(node)
        if name is not None:
            output.add(name,[transform(node,p) for p in vs],fs)
            if node in model.colors:
                output.colors.setdefault(name,[]).extend(model.colors[node])
    return output


ROSTER=('rally','coupe','larch','meridian','pika','kestrel','union','brass','parcel','nomad','tundra','solstice',
        'breakwater','switchback','outrider','vector')

def car_frames(parts):
    palette={'paint':0xffffff,'accent':0xf35838,'bronze':0xb88953,'flap':0x75392e,'tread':0x3e4548,
             'enamel':0xf5794e,'graphite':0x36434a,'glass':0x629098,'ivory':0xf1dfb8,'rubber':0x272d36,
             'alloy':0xadb3af,'tail':0xff453c,'lamp':0xffe4a3,'plate':0xf4c472}
    # Merge compatible draw surfaces and weld only matching position and colour
    # pairs. Split at MD3 v15's 4096 vertices / 8192 triangles per surface.
    groups={}
    roof=max(p[1] for node,(vs,_) in parts.parts.items() if node.startswith('common__') for p in vs)
    for node,(vs,triangles) in parts.parts.items():
        kit,material,part=node.split('__',2)
        wheel=part.startswith(('tyre_','spoke_','dish_','lug_','hub_','lip_'))
        channel='bakedpaint' if material in ('paint','bakedpaint') else 'bakedfinish'
        label=kit+'.'+channel+('.wheel' if wheel else '')
        vertices,faces,colors,indices=groups.setdefault(label,([],[],[],{}))
        color=palette.get(material,0xffffff)
        rgb=tuple((color>>shift)&255 for shift in (16,8,0))
        local=[]
        for i,p in enumerate(vs):
            c=tuple(parts.colors[node][i]) if node in parts.colors else rgb
            c=finish.swatch(material,c,p,roof)
            key=tuple(round(q,6) for q in p)+c
            if key not in indices:
                indices[key]=len(vertices);vertices.append(p);colors.append(c)
            local.append(indices[key])
        faces.extend(tuple(local[i] for i in tri) for tri in triangles)
    intact=Model()
    # Resolve coincident donor faces, including small slivers that collapse on
    # the MD3 integer grid. Mutually exclusive kits may reuse the same shape.
    occupied={}
    def priority(item):
        scope=item[0].split('.')[0]
        return 0 if scope=='common' else (1 if scope in ('tarmac','gravel','raid') else 2)
    for label,(vs,fs,colors,_) in sorted(groups.items(),key=priority):
        scope=label.split('.')[0]
        seen=occupied.setdefault(scope,set())
        common=occupied.get('common',set())
        positions=[tuple(round(q*2048) for q in p) for p in vs]
        chunk=0; indices={}; faces=[]
        def flush():
            tag=label+('#'+str(chunk) if chunk else '')
            intact.add(tag,[vs[i] for i in indices],faces)
            intact.colors[tag]=[colors[i] for i in indices]
        for tri in fs:
            a,b,c=(positions[i] for i in tri)
            ab=tuple(b[i]-a[i] for i in range(3));ac=tuple(c[i]-a[i] for i in range(3))
            if all(ab[(i+1)%3]*ac[(i+2)%3]==ab[(i+2)%3]*ac[(i+1)%3] for i in range(3)):continue
            key=tuple(sorted((a,b,c)))
            if key in seen or key in common:continue
            seen.add(key)
            if len(faces)>=8192 or len(indices)+sum(i not in indices for i in tri)>4096:
                flush();chunk+=1;indices={};faces=[]
            faces.append(tuple(indices.setdefault(i,len(indices)) for i in tri))
        if faces: flush()
    if len(intact.parts)>32: raise ValueError('MD3 exceeds the v15 surface budget')
    frames,labels = [intact],['intact']
    for panel in ('front','rear','left','right'):
        for stage in range(1,4):
            t=(stage/3)**1.17
            def crush(_,p):
                x,y,z=p
                if panel in ('front','rear'):
                    sign = 1 if panel=='front' else -1
                    w = min(1,max(0,(sign*z-.48)/1.62))
                    buckle = math.sin(w*4.6)*max(.23,min(1,(y-.25)*2.1))
                    return (x*(1+.095*t*w),y+t*(.275*buckle-.08*w),z-sign*t*.72*w)
                sign = 1 if panel=='right' else -1
                w = min(1,max(0,(sign*x-.18)/.78))
                dent = (.42+.58*math.exp(-((z-.13)/.84)**2))*w
                return (x-sign*t*.49*dent,y-t*.14*dent*(.3+max(0,y)),z+t*.115*w*math.sin(2.5*z))
            frames.append(collect(intact,crush,lambda node:node))
            labels.append(f'{panel}_{stage}')
    return frames,labels


def raw(point):
    x,y,z = point
    return (-32*z,-32*x,32*y)


def md3(name, frames, labels, output, texture_coords=None):
    # XR64 converts the MD3 basis to Y-up and reverses the winding on decode.
    parts = bytearray()
    headers = bytearray()
    for f, frame in enumerate(frames):
        verts = [raw(p) for vs, _ in frame.parts.values() for p in vs]
        lo = tuple(min(v[i] for v in verts) for i in range(3))
        hi = tuple(max(v[i] for v in verts) for i in range(3))
        radius = max(math.sqrt(sum(c*c for c in v)) for v in verts)
        headers += struct.pack('<10f16s', *lo, *hi, 0,0,0,radius, labels[f].encode())
    for label, (verts, tris) in frames[0].parts.items():
        indices = b''.join(struct.pack('<3i', *tri[::-1]) for tri in tris)
        uv = bytes(8 * len(verts))
        if texture_coords is not None and label in texture_coords:
            uv = b"".join(struct.pack("<2f", *coord) for coord in texture_coords[label])
        if label in frames[0].colors:
            # Standard swatch UVs into a 256-square RGB565 palette. XR64 reads
            # the same swatch at load time and interpolates its Gouraud colors.
            texcoords=bytearray()
            for r,g,b in frames[0].colors[label]:
                swatch=(round(r*31/255)<<11)|(round(g*63/255)<<5)|round(b*31/255)
                texcoords+=struct.pack('<2f',((swatch&255)+.5)/256,((swatch>>8)+.5)/256)
            uv=bytes(texcoords)
        xyz = bytearray()
        for frame in frames:
            vs, fs = frame.parts[label]
            normals = [[0.,0.,0.] for v in vs]
            for a,b,c in fs:
                p,q,r = [raw(vs[i]) for i in (a,b,c)]
                u,v = [q[i]-p[i] for i in range(3)], [r[i]-p[i] for i in range(3)]
                cross = [u[(i+1)%3]*v[(i+2)%3]-u[(i+2)%3]*v[(i+1)%3] for i in range(3)]
                for k in (a,b,c):
                    for i in range(3):
                        normals[k][i] += cross[i]
            for point, norm in zip(vs, normals):
                length = math.hypot(*norm) or 1
                lat = round(math.atan2(norm[1], norm[0]) * 128 / math.pi) & 255
                lng = round(math.acos(max(-1,min(1,norm[2]/length))) * 128 / math.pi) & 255
                xyz += struct.pack('<3h2B', *(round(v*64) for v in raw(point)), lng, lat)
        data = 108 + len(indices)
        end = data + len(uv) + len(xyz)
        parts += struct.pack('<4s64s10i', b'IDP3',label.encode(),0,len(frames),0,
                             len(verts),len(tris),108,data,data,data+len(uv),end)
        parts += indices + uv + xyz
    begin = 108 + len(headers)
    header = struct.pack('<4si64s9i', b'IDP3',15,name.encode(),0,len(frames),0,
                         len(frames[0].parts),0,108,begin,begin,begin+len(parts))
    (output / (name+'.md3')).write_bytes(header + headers + parts)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--forma-mcp',help=f'Path to an existing forma-mcp {VERSION} binary')
    parser.add_argument('--cars',nargs='+',choices=ROSTER,help='Bake only selected chassis')
    args=parser.parse_args()
    client=Forma(args.forma_mcp)
    try:
        with tempfile.TemporaryDirectory(dir=ROOT,prefix='.model-bake-') as temp:
            path=Path(temp)/'mesh.glb'
            hardware={}
            for body in args.cars or ROSTER:
                parts=Model()
                if body not in ('breakwater','outrider','vector'):
                    original=donor_body('rally' if body=='switchback' else body)
                    if body=='switchback':
                        original=collect(original,lambda _,p:(p[0]*1.063,p[1]*.957,p[2]*1.018),lambda n:n)
                    parts.parts.update(original.parts)
                    parts.colors.update(original.colors)
                form=coachwork.build(body,box,cylinder)
                if body in ('rally','coupe'):
                    form+='\n'+(SOURCES/(body+'.forma')).read_text()
                if form:
                    extra=client.mesh(form,path)
                    for tag,(vertices,faces) in extra.parts.items(): parts.add(tag,vertices,faces)
                try:
                    gear=fitment.source(body,fitment.Shell(parts),box,cylinder)
                except ValueError as ex:
                    raise ValueError(f'Cannot fit {body} equipment: {ex}') from ex
                extra=client.mesh(gear,path)
                for tag,(vertices,faces) in extra.parts.items(): parts.add(tag,vertices,faces)
                finish.wheel_tubs(parts)
                style=fitment.FITS[body].wheel
                if style not in hardware: hardware[style]=client.mesh(running_gear(style),path)
                for tag,(vertices,faces) in hardware[style].parts.items(): parts.add(tag,vertices,faces)
                frames,labels=car_frames(parts)
                md3(body,frames,labels,path.parent)
                print(body, sum(len(fs) for _,fs in frames[0].parts.values()),'triangles with all options',flush=True)
            cargo='\n'.join([box('timber__crate',(0,.61,0),(1.3,1.22,1.16),.024)]
                    + [box(f'band__strap{i}',(x,.61,0),(.085,1.235,1.18)) for i,x in enumerate((-.43,.43))]
                    + [box(f'band__edge{i}',(0,y,0),(1.31,.10,1.17)) for i,y in enumerate((.15,1.06))])
            prop=collect(client.mesh(cargo,path),lambda _,p:p,lambda n:n.split('__')[0])
            md3('cargo',[prop],['crate'],path.parent)
            # Finish the complete model set before replacing any shipped file.
            ASSETS.mkdir(exist_ok=True)
            for baked in sorted(path.parent.glob('*.md3')):
                baked.chmod(0o644)
                baked.replace(ASSETS/baked.name)
    finally:
        client.close()
