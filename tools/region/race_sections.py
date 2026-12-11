"""Place full-scale Welsh stage sections beside Dyfi and blend their surveyed relief."""
import csv
import gzip
import json
import math
import struct
from pathlib import Path

DATA = Path(__file__).resolve().parents[2] / 'data/region/race-sections'
METRES_LAT = 111195


class Section:
    def __init__(self, spec):
        with (DATA / spec['file']).open() as source:
            rows = list(csv.reader(source, delimiter='\t'))[1:]
        self.key = Path(spec['file']).stem
        self.nodes = [int(row[1]) for row in rows]
        self.ways = [int(row[0]) for row in rows]
        self.name = spec['name']
        self.radio_region = spec['radio_region']
        self.slot = spec['event']
        self.lat, self.lon = map(float, rows[0][2:4])
        self.mx = 111320 * math.cos(math.radians(self.lat))
        local = [((float(r[3])-self.lon)*self.mx, (float(r[2])-self.lat)*METRES_LAT) for r in rows]
        self.x0 = (round(8330-min(x for x,z in local)) if spec['side']=='east'
                   else round(-900-max(x for x,z in local)))
        self.z0 = round(spec['bottom'] - min(z for x,z in local))
        self.points = [(round(x+self.x0,1),round(z+self.z0,1)) for x,z in local]
        self.left = min(x for x,z in self.points)
        self.bottom = min(z for x,z in self.points)
        self.top = max(z for x,z in self.points)
        self.right = max(x for x,z in self.points)
        self.file = DATA / (Path(spec['file']).stem+'.hgt.gz')

    def raster_bounds(self):
        return (math.floor((self.left-320)/64)*64,math.floor((self.bottom-320)/64)*64,
                math.ceil((self.right+320)/64)*64,math.ceil((self.top+320)/64)*64)

    def load(self):
        x,z,right,top = self.raster_bounds()
        self.width = (right-x)//64+1
        count = self.width*((top-z)//64+1)
        self.heights = struct.unpack('>'+str(count)+'h', gzip.decompress(self.file.read_bytes()))

    def height(self, x, z, original):
        gap = max(self.left-x,x-self.right,self.bottom-z,z-self.top,0)
        if gap>=320:
            return original
        left,bottom,_,_ = self.raster_bounds()
        height = self.heights[((z-bottom)//64)*self.width+(x-left)//64]
        t = min(1,(320-gap)/256)
        return original + t*t*(3-2*t)*(height-original)


def sections():
    return [Section(spec) for spec in json.loads((DATA/'sections.json').read_text())]


def add_roads(venues,coords,edges,events):
    # Connect each venue to a real graph endpoint so navigation, free drive,
    # traffic and course closures all consume the same roads.
    anchors = {i for _,ids,*_ in edges for i in (ids[0],ids[-1])}
    cursor = -1
    branches = json.loads((DATA/'road-branches.json').read_text())
    deck_indices = set()
    level_decks = set()
    def add(ids, way=0, gravel=False, width=3.35):
        length = sum(math.dist(coords[a],coords[b]) for a,b in zip(ids,ids[1:]))
        if length<=0: raise ValueError(f'Empty road on way {way}')
        edges.append((way,ids,gravel,width,length,'unclassified'))
        return len(edges)-1
    starter = None
    for venue in venues:
        ids = venue.nodes
        for node,point in zip(ids,venue.points):
            if node in coords and coords[node]!=point: raise ValueError(f'Conflicting OSM node {node}')
            coords[node] = point

        side_roads = [r for r in branches if r['stage']==venue.key]
        splits = {r['junction_node'] for r in side_roads}
        # Only the carriageway directly over the Nant y Moch dam has parapets.
        dam = (ids.index(9751665229),ids.index(9751665239)) if venue.key=='nant-y-moch' else None
        if dam: splits.update((ids[dam[0]],ids[dam[1]]))
        path = []
        first = 0
        for i in range(1,len(ids)):
            way = venue.ways[i]
            if i+1<len(ids) and ids[i] not in splits and way==venue.ways[i+1]: continue
            index = add(ids[first:i+1],way)
            path.append((index,False))
            if way in (979504356,894176182) or (dam and dam[0]<=first<i<=dam[1]):
                deck_indices.add(index)
            if dam and dam[0]<=first<i<=dam[1]:
                level_decks.add(index)
            first = i

        for branch in side_roads:
            fork = branch['junction_node']
            branch_ids = [fork]
            for lon,lat in branch['points'][1:]:
                point = (round(venue.x0+(lon-venue.lon)*venue.mx,1),
                         round(venue.z0+(lat-venue.lat)*METRES_LAT,1))
                if point==coords[branch_ids[-1]]: continue
                coords[cursor] = point
                branch_ids.append(cursor)
                cursor -= 1
            add(branch_ids,branch['way_id'],branch['gravel'],2.8)
        # Approach the timed road on its tangent. This also gives a stopped
        # driver room at the end of each imported road.
        for end,interior in ((ids[0],ids[1]),(ids[-1],ids[-2])):
            p,q = coords[end],coords[interior]
            length = math.dist(p,q)
            lead = tuple(round(a+35*(a-b)/length,1) for a,b in zip(p,q))
            coords[cursor] = lead
            spur = [end,cursor]
            cursor -= 1
            if end==min((ids[0],ids[-1]),key=lambda k: abs(coords[k][0]-3500)):
                spur.append(min(anchors,key=lambda k: (math.dist(lead,coords[k]),k)))
            add(spur)
        event = (venue.name,'Rally',path,0,0)
        if venue.slot is None:
            if starter is not None: raise ValueError('Duplicate starter rally')
            starter = len(events)
            events.append(event)
        else:
            if events[venue.slot] is not None: raise ValueError('Occupied rally slot')
            events[venue.slot] = event
    if starter is None or None in events: raise ValueError('Missing rally slot')
    return starter,deck_indices,level_decks


def bake(directory):
    """Sample downloaded public AWS Terrain Tiles Skadi HGTs onto the game grid."""
    cache = {}
    def sample(lat,lon):
        south,west = math.floor(lat),math.floor(lon)
        tile = f'N{south:02d}W{-west:03d}'
        if tile not in cache:
            raw = gzip.decompress((directory/(tile+'.hgt.gz')).read_bytes())
            side = math.isqrt(len(raw)//2)
            cache[tile] = raw,side
        raw,side = cache[tile]
        u,v = (lon-west)*(side-1),(south+1-lat)*(side-1)
        a,b = min(int(u),side-2),min(int(v),side-2)
        def height(i,j):
            val, = struct.unpack_from('>h',raw,2*(j*side+i))
            if val < -500: raise ValueError(f'No elevation at {lat}, {lon}')
            return val
        return sum(height(a+i,b+j)*wx*wz for i,wx in enumerate((1-u+a,u-a))
                   for j,wz in enumerate((1-v+b,v-b)))
    for venue in sections():
        l,b,r,t = venue.raster_bounds()
        values = [round(sample(venue.lat+(z-venue.z0)/METRES_LAT,venue.lon+(x-venue.x0)/venue.mx))
                  for z in range(b,t+1,64) for x in range(l,r+1,64)]
        venue.file.write_bytes(gzip.compress(struct.pack('>'+str(len(values))+'h',*values),mtime=0))


if __name__=='__main__':
    import sys
    bake(Path(sys.argv[1]))
