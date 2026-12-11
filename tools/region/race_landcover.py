"""Bake WorldCover onto local venue coordinates and merge it into the offline map."""
import gzip
import json
import math
from pathlib import Path

from race_sections import METRES_LAT, sections

STEP = 16


def cover_path(venue):
    return venue.file.with_suffix('').with_suffix('.cover.json.gz')


def bake(venues, source):
    """The optional upstream import requires rasterio and Shapely 2.1 or later."""
    import numpy as np
    import rasterio
    from rasterio.features import shapes
    from rasterio.windows import from_bounds
    from shapely import constrained_delaunay_triangles
    from shapely.geometry import shape, box
    from shapely.geometry.polygon import orient

    with rasterio.open(source) as src:
        for v in venues:
            left = math.floor((v.left-v.x0-320)/STEP)*STEP
            right = math.ceil((v.right-v.x0+320)/STEP)*STEP
            bottom = math.floor((v.bottom-v.z0-320)/STEP)*STEP
            top = math.ceil((v.top-v.z0+320)/STEP)*STEP
            window = from_bounds(v.lon+left/v.mx,v.lat+bottom/METRES_LAT,
                                 v.lon+right/v.mx,v.lat+top/METRES_LAT,src.transform)
            grid = src.read(1,window=window,out_shape=((top-bottom)//STEP,(right-left)//STEP))
            tree_bits = np.packbits(grid==10,axis=None,bitorder='little').tobytes().hex()
            # Limit standing water to the surveyed terrain core, before the
            # surrounding heightfield transitions into the main Dyfi world.
            core = box(v.left-v.x0-64,v.bottom-v.z0-64,v.right-v.x0+64,v.top-v.z0+64)
            transform = rasterio.Affine(STEP,0,left,0,-STEP,top)
            polygons = []
            shores = []
            for geo,_ in shapes((grid==80).astype('uint8'),mask=grid==80,transform=transform):
                coast = shape(geo).buffer(0).simplify(12).intersection(core)
                if coast.is_empty:continue
                for part in getattr(coast,'geoms',[coast]):
                    if part.geom_type!='Polygon' or part.area<3600:continue
                    for tri in constrained_delaunay_triangles(part).geoms:
                        polygons.append([[round(x,1),round(z,1)] for x,z in orient(tri).exterior.coords[:-1]])
                    for ring in [part.exterior,*part.interiors]:
                        pts = list(ring.coords)
                        shores.extend([[round(x,1),round(z,1),round(u,1),round(w,1)]
                                       for (x,z),(u,w) in zip(pts,pts[1:])])
            packed = dict(left=left,top=top,width=grid.shape[1],rows=grid.shape[0],
                          trees=tree_bits,water=polygons,shore=shores)
            if v.file.name=='great-orme.hgt.gz':
                # UK Terrain Tiles continue the offshore elevation field from
                # lower-resolution bathymetry. Use sea level on the coast.
                wet=grid==80
                xs=left+(np.arange(grid.shape[1])+.5)*STEP
                zs=top-(np.arange(grid.shape[0])+.5)*STEP
                xmin,zmin,xmax,zmax=core.bounds
                wet &= (xs>=xmin-16)&(xs<=xmax+16)
                wet &= ((zs>=zmin-16)&(zs<=zmax+16))[:,None]
                packed['sea']=np.packbits(wet,axis=None,bitorder='little').tobytes().hex()
            data = json.dumps(packed,separators=(',',':')).encode()
            cover_path(v).write_bytes(gzip.compress(data,mtime=0))
            print(v.name,round(np.count_nonzero(grid==10)/grid.size*100,1),'% trees,',len(polygons),'water triangles')


def apply(venues,minx,minz,width,rows,woodland,table):
    areas,faces,edges = [],[],[]
    seas,sea_bits = [],[]
    for v in venues:
        data=json.loads(gzip.decompress(cover_path(v).read_bytes()))
        bits=bytes.fromhex(data['trees'])
        left,top = v.x0+data['left'],v.z0+data['top']
        right,bottom = left+STEP*data['width'],top-STEP*data['rows']
        if 'sea' in data:
            seas.append('{%d,%d,%d,%d,%d}'%(left,top,data['width'],data['rows'],len(sea_bits)))
            sea_bits.extend(map(str,bytes.fromhex(data['sea'])))
        areas.append('{%d,%d,%d,%d}'%(left,bottom,right,top))
        for j in range(max(0,math.ceil((bottom-minz-16)/32)),min(rows,math.ceil((top-minz-16)/32))):
            z=minz+j*32+16
            source_row=math.ceil((top-z)/STEP)-1
            for i in range(max(0,math.ceil((left-minx-16)/32)),min(width,math.ceil((right-minx-16)/32))):
                x=minx+i*32+16
                src=source_row*data['width']+(x-left)//STEP
                dst=j*width+i
                if bits[src//8] & (1<<(src%8)):woodland[dst//8]|=1<<(dst%8)
                else:woodland[dst//8]&=~(1<<(dst%8))
        def point(x,z):
            return '{%d,%d}'%(round((v.x0+x)*10),round((v.z0+z)*10))
        faces.extend('{'+','.join(point(x,z) for x,z in tri)+'}' for tri in data['water'])
        edges.extend('{'+point(x,z)+','+point(u,w)+'}' for x,z,u,w in data['shore'])
    table('RawSeaGrid','raceSeaGrids',seas)
    table('uint8_t','raceSeaBits',sea_bits)
    table('WorldBox','raceCoverAreas',areas)
    table('RawWaterFace','raceWaterFaces',faces)
    table('RawWaterEdge','raceShoreEdges',edges)


if __name__=='__main__':
    import sys
    bake(sections(),Path(sys.argv[1]))
