#!/usr/bin/env python3
"""Bake licensed vehicle bodies and original Forma MCP coachwork into XR64 MD3s. Requires Python 3 and node/npx."""
import argparse
import gzip
import json
import math
from models import coachwork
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


def car_source(body):
    """Forma-authored removable race hardware, located in the shared axle frame."""
    hatch=body=='rally'
    code=[(SOURCES/(body+'.forma')).read_text()]
    deck,wing_z=(1.34,-1.59) if hatch else (1.11,-1.83)
    for kit,width,rise,chord in [('club',1.45,.045,.15),('sport',1.78,.16,.22),('works',2.03,.31,.31)]:
        wy=deck+rise
        code.append(box(f'{kit}__paint__aerofoil',(0,wy,wing_z),(width,.054,chord),.024,(7,0,0)))
        for side in (-1,1):
            tag='l' if side<0 else 'r'
            code.append(box(f'{kit}__graphite__stay_{tag}',(side*.60,deck+rise*.48,wing_z),
                            (.045,rise+.12,.14),.012,(-12,0,0)))
            if kit!='club':
                code.append(box(f'{kit}__graphite__endplate_{tag}',(side*width*.49,wy+.007,wing_z),
                                (.038,.11 if kit=='sport' else .17,chord+.10),.011))
                code.append(box(f'{kit}__graphite__rocker_{tag}',(side*.947,.32,-.02),
                                (.104,.082,1.62),.024))
            if kit=='works':
                code.append(box(f'works__paint__canard_{tag}',(side*.931,.48,1.84),
                                (.17,.035,.34),.015,(8,0,side*10)))
    for i,x in enumerate((-.52,-.17,.17,.52)):
        code.append(cylinder(f'raid__graphite__case{i}',(x,1.012 if hatch else .875,1.96),.126,.148,'z',12))
        code.append(cylinder(f'raid__lamp__lens{i}',(x,1.012 if hatch else .875,2.043),.110,.022,'z',12))
        code.append(box(f'works__graphite__fin{i}',(x,.31,-1.88),(.035,.18,.38),.012,(-15,0,0)))
    for side in (-1,1):
        tag='l' if side<0 else 'r'
        code.append(box(f'common__graphite__mirrorstem{tag}',(side*.948,1.04,.54),(.15,.040,.068),.012))
        code.append(box(f'common__paint__mirrorcase{tag}',(side*1.046,1.076,.54),(.182,.091,.115),.029))
        code.append(box(f'common__glass__mirrorglass{tag}',(side*1.045,1.076,.477),(.14,.059,.012),.007))
    for i,x in enumerate((-.10,.10)):
        code.append(cylinder(f'common__alloy__exhaust{i}',(-.57+x,.29,-1.90),.073,.28,'z',12))
        code.append(cylinder(f'common__rubber__bore{i}',(-.57+x,.29,-2.047),.052,.011,'z',12))
    for side in (-1,1):
        for end,z in [('f',1.30),('r',-1.30)]:
            label=('l' if side<0 else 'r')+end
            for kit,radius,rim,spokes in [('tarmac',.377,.271,5),('gravel',.401,.224,4),('raid',.448,.236,3)]:
                # A turned tyre profile has rounded sidewalls and separate rim lips.
                profile=f'revolve([(0.0,-0.143),({radius-.063:.4f},-0.143),({radius-.014:.4f},-0.120),({radius},-0.096),({radius},0.096),({radius-.014:.4f},0.120),({radius-.063:.4f},0.143),(0.0,0.143)],segs=20) | rot(0,90,0)'
                code.append(pipe(f'{kit}__rubber__tyre_{label}',profile,(side*.895,radius,z)))
                code.append(cylinder(f'{kit}__alloy__lip_{label}',(side*1.038,radius,z),rim,.020,'x',16))
                code.append(cylinder(f'{kit}__graphite__dish_{label}',(side*1.051,radius,z),rim*.91,.014,'x',16))
                for spoke in range(spokes):
                    angle=math.pi*spoke/spokes
                    material={'tarmac':'alloy','gravel':'ivory','raid':'bronze'}[kit]
                    code.append(box(f'{kit}__{material}__spoke_{label}{spoke}',(side*1.06,radius,z),
                                    (.022,.043,rim*1.78),.009,(math.degrees(angle),0,0)))
                code.append(cylinder(f'{kit}__alloy__hub_{label}',(side*1.073,radius,z),rim*.25,.022,'x',10))
                if kit!='tarmac':
                    tread=8 if kit=='gravel' else 12
                    for k in range(tread):
                        a=2*math.pi*k/tread
                        code.append(box(f'{kit}__tread__lug_{label}{k}',
                            (side*.895,radius+(radius-.016)*math.cos(a),z+(radius-.016)*math.sin(a)),
                            (.230,.04,.063 if kit=='gravel' else .083),rotation=(360*k/tread,0,0)))
                    code.append(box(f'{kit}__flap__mudflap_{label}',(side*.899,.285,z-.42),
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

    def decal(node,axis,u0,u1,z0,z1,side,offset,steps):
        vs,fs=[],[]
        for i in range(steps+1):
            z=z0+(z1-z0)*i/steps
            for u in (u0,u1):
                at=sample(axis,u,z,side)
                if at is None: return
                at+=side*offset
                vs.append((u,at,z) if axis==1 else (at,u,z))
        for i in range(steps):
            a=2*i
            fs.extend(((a,a+2,a+3),(a,a+3,a+1)))
        if axis==0 and side>0: fs=[tuple(reversed(f)) for f in fs]
        model.add(node,vs,fs)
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
        # Parametric grid on a projected quadrilateral, listed bottom-left,
        # bottom-right, top-left, top-right. Donor coordinates remain untouched.
        vertices,faces,colors=[],[],[]
        for row in range(rows+1):
            t=row/rows
            for col in range(columns+1):
                u=col/columns
                a,b=(tuple(p[i]+u*(q[i]-p[i]) for i in range(2))
                     for p,q in ((quad[0],quad[1]),(quad[2],quad[3])))
                uv=tuple(a[i]+t*(b[i]-a[i]) for i in range(2))
                at=sample(axis,*uv,side)
                if at is None: return
                at+=side*offset
                if axis==0: point=(at,*uv)
                elif axis==1: point=(uv[0],at,uv[1])
                else: point=(*uv,at)
                vertices.append(point)
                colors.append(shade(u,t))
        for row in range(rows):
            for col in range(columns):
                a=row*(columns+1)+col;b=a+1;c=a+columns+1;d=c+1
                faces.extend(((a,b,c),(b,d,c)))
        # X and Z faces derive their normal from increasing first/second axis.
        orient=1 if axis!=1 else -1
        area=(quad[1][0]-quad[0][0])*(quad[2][1]-quad[0][1])-(quad[1][1]-quad[0][1])*(quad[2][0]-quad[0][0])
        if area*orient*side<0: faces=[tuple(reversed(f)) for f in faces]
        part='common__bakedfinish__'+label
        model.add(part,vertices,faces)
        model.colors.setdefault(part,[]).extend(colors)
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

# These visual mount heights/z positions are in the common wheel coordinate system.
# Equipment bolted to a van's roof or a pickup's tailgate follows its own coachwork.
MOUNTS={
    'larch':(1.89,-1.84,1.93),'meridian':(1.10,-2.14,2.16),'pika':(1.86,-1.57,2.04),
    'kestrel':(1.93,-1.64,1.80),'union':(1.01,-2.26,2.18),'brass':(1.19,-1.60,1.61),
    'parcel':(2.62,-2.38,1.99),'nomad':(1.96,-2.23,2.38),'tundra':(1.35,-1.96,2.00),
    'solstice':(.97,-2.00,2.27),'breakwater':(1.14,-2.13,2.13),'switchback':(1.56,-1.72,2.13),
    'outrider':(1.33,-2.13,2.13),'vector':(.65,-2.16,2.21),
}


def fitted_parts(name,common):
    deck,wing_z,nose=MOUNTS[name]
    def place(node,p):
        x,y,z=p
        part=node.split('__')[2]
        if part.startswith(('aerofoil','stay_','endplate')):
            return x,y+deck-1.11,z+wing_z+1.83
        if part.startswith(('splitter','canard','sumpguard','case','lens')):
            return x,y,z+nose-1.98
        if part.startswith(('exhaust','bore','fin')):
            return x,y,z+wing_z+1.83
        return p
    def select(node):
        # Donors have their own fitted mirrors. CAD trucks share the bolt-on pair.
        if '__mirror' in node and name not in ('breakwater','outrider'): return None
        return node
    return collect(common,place,select)


def car_frames(parts):
    palette={'paint':0xffffff,'accent':0xf35838,'bronze':0xb88953,'flap':0x75392e,'tread':0x3e4548,
             'enamel':0xf5794e,'graphite':0x36434a,'glass':0x629098,'ivory':0xf1dfb8,'rubber':0x272d36,
             'alloy':0xadb3af,'tail':0xff453c,'lamp':0xffe4a3,'plate':0xf4c472}
    # Merge compatible draw surfaces and weld only matching position and colour
    # pairs. Split at MD3 v15's 4096 vertices / 8192 triangles per surface.
    groups={}
    for node,(vs,triangles) in parts.parts.items():
        kit,material,part=node.split('__',2)
        wheel=part.startswith(('tyre_','spoke_','dish_','lug_','hub_','lip_'))
        finish='bakedpaint' if material in ('paint','bakedpaint') else 'bakedfinish'
        label=kit+'.'+finish+('.wheel' if wheel else '')
        vertices,faces,colors,indices=groups.setdefault(label,([],[],[],{}))
        color=palette.get(material,0xffffff)
        rgb=tuple((color>>shift)&255 for shift in (16,8,0))
        local=[]
        for i,p in enumerate(vs):
            c=tuple(parts.colors[node][i]) if node in parts.colors else rgb
            key=tuple(round(q,6) for q in p)+c
            if key not in indices:
                indices[key]=len(vertices);vertices.append(p);colors.append(c)
            local.append(indices[key])
        faces.extend(tuple(local[i] for i in tri) for tri in triangles)
    intact=Model()
    for label,(vs,fs,colors,_) in groups.items():
        chunk=0; indices={}; faces=[]
        def flush():
            tag=label+('#'+str(chunk) if chunk else '')
            intact.add(tag,[vs[i] for i in indices],faces)
            intact.colors[tag]=[colors[i] for i in indices]
        for tri in fs:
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
                template=body if body in ('rally','coupe') else 'coupe'
                if template not in hardware:
                    hardware[template]=client.mesh(car_source(template),path)
                parts=(collect(hardware[template],lambda _,p:p,lambda n:n)
                       if body==template else fitted_parts(body,hardware[template]))
                if body not in ('breakwater','outrider','vector'):
                    original=donor_body('rally' if body=='switchback' else body)
                    if body=='switchback':
                        original=collect(original,lambda _,p:(p[0]*1.063,p[1]*.957,p[2]*1.018),lambda n:n)
                    parts.parts.update(original.parts)
                    parts.colors.update(original.colors)
                form=coachwork.build(body,box,cylinder)
                if form:
                    extra=client.mesh(form,path)
                    for tag,(vertices,faces) in extra.parts.items(): parts.add(tag,vertices,faces)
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
