#!/usr/bin/env python3
"""Regenerate Forzageddon's original Quake III MD3 placeholders in metres."""
import math
from pathlib import Path
import struct

ASSETS = Path(__file__).resolve().parents[1] / 'assets'


class Geometry:
    def __init__(self):
        self.parts = {}

    def piece(self, material, points, faces):
        verts, indices = self.parts.setdefault(material, ([], []))
        offset = len(verts)
        verts.extend(points)
        for face in faces:
            for i in range(1, len(face)-1):
                indices.append(tuple(offset + face[j] for j in (0, i, i+1)))

    def hull(self, mat, sections):
        """Sections along z describe width and height at each corner."""
        pts = [(side * w, y, z) for z, low, high, bottom, top in sections
               for side, w, y in ((-1, low, bottom), (-1, high, top),
                                   (1, high, top), (1, low, bottom))]
        faces = [(0, 1, 2, 3)]
        for i in range(len(sections)-1):
            for j in range(4):
                a, b = 4*i+j, 4*i+(j+1)%4
                faces.append((a, a+4, b+4, b))
        end = len(pts)-1
        faces.append((end, end-1, end-2, end-3))
        self.piece(mat, pts, faces)

    def box(self, mat, x, y, z, w, h, d):
        pts = [(x+dx*w/2, y+dy*h/2, z+dz*d/2) for dz in (-1, 1)
               for dx, dy in ((-1,-1), (-1,1), (1,1), (1,-1))]
        self.piece(mat, pts, [(0,1,2,3), (4,7,6,5), (0,4,5,1), (1,5,6,2),
                              (2,6,7,3), (3,7,4,0)])

    def wheel(self, mat, cx, cy, cz, width, radius):
        sides = 10
        pts = [(cx+side*width/2, cy+radius*math.cos(2*math.pi*i/sides),
                cz+radius*math.sin(2*math.pi*i/sides)) for side in (-1,1)
               for i in range(sides)]
        faces = [tuple(reversed(range(sides))), tuple(range(sides, 2*sides))]
        for i in range(sides):
            j = (i+1) % sides
            faces.append((i,j,sides+j,sides+i))
        self.piece(mat, pts, faces)


def rally_car():
    g = Geometry()
    g.hull('graphite', [(-2.10,.88,.95,.27,.54),(1.72,.89,.97,.26,.56),
                        (2.12,.84,.86,.27,.49)])
    g.hull('enamel', [(-2.03,.96,.91,.50,.84),(-1.48,.96,.94,.52,.95),
                      (.46,.98,.89,.53,.90),(2.04,.89,.84,.48,.67)])
    g.hull('glass', [(-1.51,.85,.82,.89,.97),(-.95,.87,.69,.90,1.43),
                     (.18,.86,.67,.91,1.44),(.90,.84,.80,.85,.91)])
    g.hull('ivory', [(-.98,.70,.65,1.40,1.46),(.22,.69,.62,1.41,1.47)])
    for side in (-1,1):
        for z in (-1.22,1.25):
            g.wheel('rubber', side*.90,.40,z,.30,.40)
            g.wheel('alloy', side*1.056,.40,z,.026,.245)
            g.wheel('graphite', side*1.073,.40,z,.01,.088)
        g.box('graphite',side*.83,1.17,-.55,.09,.46,.085)
        g.box('graphite',side*.67,.98,-1.73,.11,.34,.14)
        g.box('tail',side*.61,.70,-2.047,.53,.17,.045)
        g.box('lamp',side*.60,.60,2.045,.42,.12,.08)
        g.box('enamel',side*.97,1.01,.50,.22,.11,.15)
        g.box('graphite',side*.975,.54,.04,.055,.10,1.26)
    g.box('ivory',0,1.17,-1.78,2.04,.10,.35)
    # A full-width tail insert, split lamp lenses, hatch release and rear diffuser.
    g.box('graphite',0,.70,-2.052,1.76,.23,.036)
    for side in (-1,1):
        for strip in (-.14, 0, .14):
            g.box('tail',side*.64+strip,.708,-2.077,.115,.129,.025)
        g.box('lamp',side*.35,.706,-2.077,.085,.11,.025)
        g.box('alloy',side*.72,.32,-2.112,.15,.07,.09)
    g.box('ivory',0,.86,-2.027,.60,.028,.03)
    g.box('graphite',0,.56,-2.059,.44,.17,.04)
    g.box('plate',0,.58,-2.085,.30,.095,.025)
    g.box('graphite',0,.52,2.045,.60,.16,.09)
    # Ivory bonnet flash and roof vent follow the upper silhouette.
    g.piece('ivory', [(-.51,.905,.64),(-.24,.905,.64),(-.29,.681,1.99),
                      (-.55,.681,1.99)], [(0,1,2,3)])
    g.box('graphite',0,1.50,-.02,.37,.09,.27)
    # Parallel flash stripes visually tie the spoiler, deck and roof together.
    for x,w in ((-.38,.16),(-.21,.07)):
        g.box('enamel',x,1.224,-1.78,w,.012,.35)
        g.box('enamel',x,1.473,-.40,w,.016,1.06)
    # Rear quarter window trim and heated glass lines.
    for k in range(3):
        q = .24 + k*.15
        yy = .97 + q*.46
        zz = -1.51 + q*.56
        g.box('glassline',0,yy+.005,zz-.012,1.37-q*.15,.014,.015)
    for side in (-1, 1):
        g.box('ivory',side*.956,.725,-.05,.034,.25,.58)
        g.box('graphite',side*.978,.735,-.045,.013,.15,.055)
    return g


def pedestrian(stride):
    g = Geometry()
    for side in (-1,1):
        off = side*stride
        g.box('denim',side*.115,.42,.10*off,.175,.60,.19)
        g.box('rubber',side*.115,.100,.062+.19*off,.18,.18,.28)
        g.box('jacket',side*.275,1.06,-.095*off,.135,.44,.15)
        g.box('skin',side*.276,.81,-.15*off,.12,.13,.14)
    g.box('jacket',0,1.07,0,.43,.65,.25)
    g.box('reflector',0,1.07,0,.433,.075,.255)
    g.box('skin',0,1.545,0,.251,.30,.238)
    g.box('graphite',0,1.72,-.012,.27,.095,.26)
    return g


def crate():
    g = Geometry()
    g.box('timber',0,.61,0,1.30,1.22,1.16)
    for x in (-.43,.43):
        g.box('band',x,.61,0,.085,1.235,1.18)
    for y in (.15,1.06):
        g.box('band',0,y,0,1.31,.10,1.17)
    return g


def raw(point):
    x,y,z = point
    return (-32*z,-32*x,32*y)


def md3(name, frames):
    # XR64 converts the MD3 basis to Y-up and reverses the winding on decode.
    parts = bytearray()
    headers = bytearray()
    for f, frame in enumerate(frames):
        verts = [raw(p) for vs, _ in frame.parts.values() for p in vs]
        lo = tuple(min(v[i] for v in verts) for i in range(3))
        hi = tuple(max(v[i] for v in verts) for i in range(3))
        radius = max(math.sqrt(sum(c*c for c in v)) for v in verts)
        headers += struct.pack('<10f16s', *lo, *hi, 0,0,0,radius, f'pose{f}'.encode())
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
    (ASSETS / (name+'.md3')).write_bytes(header + headers + parts)


if __name__ == '__main__':
    ASSETS.mkdir(exist_ok=True)
    md3('rally', [rally_car()])
    md3('marshal', [pedestrian(-1), pedestrian(1)])
    md3('cargo', [crate()])
