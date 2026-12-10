#!/usr/bin/env python3
"""Bake original Forma MCP meshes into XR64 MD3s. Requires Python 3 and node/npx."""
import argparse
import json
import math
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


def car_source(body):
    hatch = body=='rally'
    code = [(SOURCES/(body+'.forma')).read_text()]
    nose, tail = (1.97,-1.95) if hatch else (2.27,-2.23)
    shoulder, roof, rearRoof = (.98,1.61,-1.23) if hatch else (.86,1.33,-.55)
    for side in (-1,1):
        tag = 'l' if side<0 else 'r'
        code.append(box(f'common__graphite__sill_{tag}',(side*.935,.39,0),(.09,.16,1.48)))
        code.append(box(f'common__ivory__doorstripe_{tag}',(side*.973,.69,-.02),(.035,.09,1.42)))
        code.append(box(f'common__paint__mirror_{tag}',(side*.94,shoulder+.14,.56),(.22,.103,.155),.03))
        code.append(box(f'common__ivory__bpost_{tag}',(side*.753,(shoulder+roof)*.5,-.4),
                        (.061,roof-shoulder,.071),rotation=(0,0,side*(15 if hatch else 20))))
        code.append(box(f'common__lamp__headlamp_{tag}',(side*.58, .651 if hatch else .545,nose+.015),
                        (.40,.12,.06),.022))
        code.append(box(f'common__tail__rearlamp_{tag}',(side*.612,.77 if hatch else .65,tail),
                        (.34,.14,.065),.018))
        code.append(box(f'common__lamp__reverse_{tag}',(side*.395,.77 if hatch else .65,tail),
                        (.068,.095,.07)))
        for kit,wingWidth,wingY,wingZ in [('tarmac',1.98,roof+.05 if hatch else 1.28,rearRoof if hatch else -1.99),
                                           ('gravel',1.74,roof+.015 if hatch else 1.04,rearRoof if hatch else -1.95),
                                           ('raid',1.48,roof if hatch else 1.10,rearRoof if hatch else -2.0)]:
            if side<0:
                code.append(box(f'{kit}__ivory__wing',(0,wingY,wingZ),(wingWidth,.073,.31),.027))
                code.append(box(f'{kit}__paint__wingflash',(-.34,wingY+.039,wingZ),(.21,.013,.30)))
            height = .14 if hatch else wingY-.83
            code.append(box(f'{kit}__graphite__wingstay_{tag}',(side*wingWidth*.38,wingY-height*.5,wingZ),
                            (.075,height,.16)))
        for end,z in [('f',1.30),('r',-1.30)]:
            label = f'{tag}{end}'
            for kit,radius,rim,spokes in [('tarmac',.377,.274,5),('gravel',.401,.224,4),('raid',.448,.236,3)]:
                cy = radius
                # Polygon tyres and individually modelled spokes read at arcade camera distance.
                code.append(cylinder(f'{kit}__rubber__tyre_{label}',(side*.895,cy,z),radius,.27,'x',16))
                code.append(cylinder(f'{kit}__graphite__dish_{label}',(side*1.034,cy,z),rim,.025,'x',12))
                for spoke in range(spokes):
                    angle = 180*spoke/spokes
                    material = 'alloy' if kit=='tarmac' else 'ivory' if kit=='gravel' else 'bronze'
                    code.append(box(f'{kit}__{material}__spoke_{label}{spoke}',(side*1.051,cy,z),
                                    (.022,.046,rim*1.82),rotation=(angle,0,0)))
                code.append(cylinder(f'{kit}__alloy__hub_{label}',(side*1.060,cy,z),rim*.27,.035,'x',8))
                if kit!='tarmac':
                    tread = 7 if kit=='gravel' else 10
                    for k in range(tread):
                        a=2*math.pi*k/tread
                        code.append(box(f'{kit}__tread__lug_{label}{k}',
                            (side*.905,cy+(radius-.018)*math.cos(a),z+(radius-.018)*math.sin(a)),
                            (.25,.046,.078 if kit=='gravel' else .103),rotation=(360*k/tread,0,0)))
                    code.append(box(f'{kit}__flap__mudflap_{label}',(side*.899,.285,z-.42),
                                    (.275,.32,.052),rotation=(-9,0,0)))
    for i,x in enumerate((-.38,-.16)):
        code.append(box(f'common__accent__rooflash{i}',(x,roof+.006,-.60 if hatch else -.16),
                        (.15 if i==0 else .058,.01,1.48 if hatch else .74)))
    # Follow the changes of bonnet slope with two strips. Race numbers use
    # raised, narrow strokes so they stay readable without texture filtering.
    strips = [(1.20,.900,.63,4.2),(1.72,.826,.40,15.2)] if hatch else [(1.25,.814,.28,4.1),(1.78,.728,.82,10.6)]
    for i,(z,y,length,slope) in enumerate(strips):
        for j,(x,width) in enumerate(((-.31,.158),(-.15,.048))):
            code.append(box(f'common__ivory__bonnetflash_{i}{j}',(x,y+.012,z),(width,.018,length),rotation=(slope,0,0)))
    for i in range(3):
        code.append(box(f'common__graphite__louver{i}',(.35,.91-i*.013 if hatch else .813-i*.011,1.08+i*.108),
                        (.34,.034,.054),rotation=(5,0,0)))
    for side in (-1,1):
        sign='l' if side<0 else 'r'
        code.append(box(f'common__ivory__numberplate_{sign}',(side*.965,.701,.018),(.057,.346,.52),.009))
        outer=side*1.001
        code.append(box(f'common__graphite__one_{sign}',(outer,.705,-.113),(.018,.224,.036)))
        code.append(box(f'common__graphite__sevenbar_{sign}',(outer,.798,.067),(.018,.037,.155)))
        code.append(box(f'common__graphite__sevenleg_{sign}',(outer,.696,.084),(.018,.216,.038),rotation=(18,0,0)))
    tail_y=1.36 if hatch else 1.07
    tail_z=-1.52 if hatch else -1.02
    for i in range(3):
        code.append(box(f'common__glassline__rearheat{i}',(0,tail_y+i*.043,tail_z+i*(.040 if hatch else .10)),
                        (1.12,.014,.028)))
    code.append(box('common__graphite__vent',(0,roof+.057,-.28 if hatch else -.12),(.39,.09,.28),.035))
    code.append(box('common__plate__plate',(0,.59 if hatch else .55,tail-.03),(.36,.119,.039)))
    for i,x in enumerate((-.51,-.17,.17,.51)):
        code.append(cylinder(f'raid__graphite__lightcase{i}',(x,.91,nose+.006),.143,.113,'z',10))
        code.append(cylinder(f'raid__lamp__lamp{i}',(x,.91,nose+.069),.117,.02,'z',10))
    code.append(box('raid__alloy__skidplate',(0,.38,nose-.10),(1.39,.068,.51),.031,(-12,0,0)))
    code.append(box('raid__graphite__rack',(0,roof+.082,-.27),(.96,.095,.62),.041))
    return '\n'.join(code)


def person_source(style):
    code = [(SOURCES/(style+'.forma')).read_text()]
    sleeve,leg,skin=('jacket','denim','skin') if style=='marshal' else ('coat','slate','umber')
    for side,tag in [(-1,'l'),(1,'r')]:
        code.extend([
            box(f'arm{tag}__{sleeve}__sleeve',(side*.292,1.195,-.01),(.17,.302,.179),.039,(side*6,0,side*9)),
            box(f'arm{tag}__{skin}__forearm',(side*.323, .942,.017),(.13,.25,.135),.031,(-11,0,side*3)),
            box(f'arm{tag}__graphite__glove',(side*.332,.785,.04),(.139,.129,.15),.026),
            box(f'leg{tag}__{leg}__thigh',(side*.122,.664,0),(.189,.32,.218),.038),
            box(f'leg{tag}__{leg}__shin',(side*.133,.351,-.004),(.171,.315,.184),.031),
            box(f'leg{tag}__rubber__boot',(side*.136,.118,.053),(.192,.186,.29),.032),
            box(f'leg{tag}__bronze__sole',(side*.136,.042,.060),(.199,.06,.292),.016),
        ])
    return '\n'.join(code)


def collect(model, transform, group):
    output = Model()
    for node,(vs,fs) in model.parts.items():
        name = group(node)
        if name is not None:
            output.add(name,[transform(node,p) for p in vs],fs)
    return output


def car_frames(parts):
    def group(node):
        kit,material,part = node.split('__',2)
        wheel = part.startswith(('tyre_','spoke_','dish_','lug_','hub_'))
        return kit+'.'+material+('.wheel' if wheel else '')
    intact = collect(parts,lambda _,p:p,group)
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
            frames.append(collect(parts,crush,group))
            labels.append(f'{panel}_{stage}')
    return frames,labels


def walk(node,p,stride):
    if node.startswith(('arm','leg')):
        arm=node.startswith('arm')
        side=-1 if node.split('__')[0].endswith('l') else 1
        angle=math.radians(stride*side*(-23 if arm else 22))
        x,y,z=p
        pivot=1.325 if arm else .824
        return x,pivot+math.cos(angle)*(y-pivot)-math.sin(angle)*z,math.sin(angle)*(y-pivot)+math.cos(angle)*z
    return p


def bake_people(client,person,style,path):
    def material(node): return node.split('__')[1]
    poses=[collect(person,lambda n,p:walk(n,p,s),material) for s in (-1,1)]
    md3(style,poses,['step_l','step_r'],path.parent)
    if style!='marshal':
        return
    seams=client.mesh('\n'.join([
        cylinder('head__seam',(0,1.447,0),.086,.034,'y',8),
        cylinder('torso__seam',(0,1.484,-.01),.070,.026,'y',8),
        cylinder('arml__seam',(-.269,1.355,-.01),.054,.031,'y',8),
        cylinder('legl__seam',(-.12,.835,0),.069,.026,'y',8)]),path)
    for label,channel in [('head','head'),('torso','torso'),('arm','arml'),('leg','legl')]:
        subset=collect(person,lambda _,p:p,lambda n:material(n) if n.startswith(channel+'__') else None)
        cap,faces=seams.parts[channel+'__seam']
        subset.add('wound',cap,faces)
        vs=[p for verts,_ in subset.parts.values() for p in verts]
        center=[(min(p[i] for p in vs)+max(p[i] for p in vs))/2 for i in range(3)]
        centered=collect(subset,lambda _,p:tuple(p[i]-center[i] for i in range(3)),lambda n:n)
        md3('gib_'+label,[centered],['debris'],path.parent)


def raw(point):
    x,y,z = point
    return (-32*z,-32*x,32*y)


def md3(name, frames, labels, output):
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
    args=parser.parse_args()
    client=Forma(args.forma_mcp)
    try:
        with tempfile.TemporaryDirectory(dir=ROOT,prefix='.model-bake-') as temp:
            path=Path(temp)/'mesh.glb'
            for body in ('rally','coupe'):
                frames,labels=car_frames(client.mesh(car_source(body),path))
                md3(body,frames,labels,path.parent)
            for style in ('marshal','spectator'):
                bake_people(client,client.mesh(person_source(style),path),style,path)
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
