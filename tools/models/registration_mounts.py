"""Fit rear number plates to the existing MD3 chassis and rear crush frames."""
import struct
from pathlib import Path
from player_footprints import ROOT, NAMES


def surfaces(path, frame):
    data = path.read_bytes()
    offset = struct.unpack_from('<i', data, 100)[0]
    for _ in range(struct.unpack_from('<i', data, 84)[0]):
        name = data[offset+4:offset+68].split(b'\0')[0]
        _, _, _, count, triangles, indices, _, _, xyz, end = struct.unpack_from('<10i', data, offset+68)
        if b'.wheel' not in name:
            vertices = []
            for i in range(count):
                x, y, z = struct.unpack_from('<3h', data, offset+xyz+(frame*count+i)*8)
                vertices.append((-y/2048, z/2048, -x/2048))
            for i in range(triangles):
                yield tuple(vertices[j] for j in struct.unpack_from('<3i', data, offset+indices+12*i))
        offset += end


def rear_depth(mesh, x, y):
    depth = 0
    for (ax, ay, az), (bx, by, bz), (cx, cy, cz) in mesh:
        det = (bx-ax)*(cy-ay) - (by-ay)*(cx-ax)
        if abs(det) < 1e-8:
            continue
        u = ((x-ax)*(cy-ay) - (y-ay)*(cx-ax))/det
        v = ((bx-ax)*(y-ay) - (by-ay)*(x-ax))/det
        if u >= 0 and v >= 0 and u+v <= 1:
            depth = min(depth, az + u*(bz-az) + v*(cz-az))
    return depth


def mount(path, frame):
    mesh = list(surfaces(path, frame))
    for height in (.646, .78, .90, .52, 1.05):
        depths = [rear_depth(mesh,x,height+dy) for x in (-.23,0,.23) for dy in (-.05,0,.05)]
        if max(depths) < -.8:
            return height, min(depths)-.006
    raise ValueError(f'No plate surface for {path.name} frame {frame}')


if __name__ == '__main__':
    lines = ['// Generated from the chassis and rear damage frames by tools/models/registration_mounts.py.']
    for name in NAMES:
        points = [mount(ROOT/'assets'/f'{name}.md3',frame) for frame in (0,4,5,6)]
        lines.append('    {'+', '.join(f'{{{y:.3f}f,{z:.3f}f}}' for y,z in points)+'}, // '+name)
    (ROOT/'src/registration_mounts.inc').write_text('\n'.join(lines)+'\n')
