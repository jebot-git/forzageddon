"""Bake the stock MD3s' horizontal convex silhouettes and roof heights for physics."""

import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
NAMES = ("rally coupe larch meridian pika kestrel union brass parcel nomad tundra "
         "solstice breakwater switchback outrider vector").split()


def hull(points):
    def chain(vertices):
        edge = []
        for p in vertices:
            while len(edge) >= 2:
                a, b = edge[-2:]
                if (b[0]-a[0])*(p[1]-a[1]) > (b[1]-a[1])*(p[0]-a[0]):
                    break
                edge.pop()
            edge.append(p)
        return edge[:-1]

    points = sorted(set(points))
    return chain(points) + chain(reversed(points))


def vertices(path):
    data = path.read_bytes()
    if data[:4] != b'IDP3' or struct.unpack_from('<i', data, 4)[0] != 15:
        raise ValueError(f'Unsupported MD3: {path}')
    ns = struct.unpack_from('<i', data, 84)[0]
    offset = struct.unpack_from('<i', data, 100)[0]
    for _ in range(ns):
        name = data[offset+4:offset+68].split(b'\0')[0].decode()
        _, _, _, count, _, _, _, _, xyz, end = struct.unpack_from('<10i', data, offset+68)
        if name.split('.')[0] in ('common', 'tarmac', 'club'):
            for i in range(count):
                x, y, z = struct.unpack_from('<3h', data, offset+xyz+i*8)
                yield (-y/2048, z/2048, -x/2048)
        offset += end


if __name__ == '__main__':
    lines = ['// Generated from stock car MD3 frame zero by tools/models/player_footprints.py.']
    roof = []
    for index, name in enumerate(NAMES):
        points = list(vertices(ROOT / 'assets' / f'{name}.md3'))
        contour = hull([(x,z) for x,y,z in points])
        lines.append(f'constexpr RoadPoint playerHull{index}[]{{ // {name}')
        for start in range(0,len(contour),4):
            lines.append('    '+','.join(f'{{{x:.5f}f,{z:.5f}f}}' for x,z in contour[start:start+4])+',')
        lines.append('};')
        roof.append(max(y for x,y,z in points))
    lines += ['constexpr std::span<const RoadPoint> playerHulls[]{',
              '    '+','.join(f'playerHull{i}' for i in range(len(NAMES)))+'};',
              'constexpr float playerRoofs[]{'+','.join(f'{v:.5f}f' for v in roof)+'};']
    (ROOT / 'src' / 'player_footprints.inc').write_text('\n'.join(lines)+'\n')
