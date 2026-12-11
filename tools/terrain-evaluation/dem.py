"""Cross-check the generated raster against GDAL 3.10+ and the five pinned local sources."""
import ctypes as C
from ctypes.util import find_library
import gzip
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'tools/region'))
import generate
import race_sections

gdal = C.CDLL(find_library('gdal'))
P, I, D, S = C.c_void_p, C.c_int, C.c_double, C.c_char_p
def bind(name, result, *args):
    f = getattr(gdal, name)
    f.restype, f.argtypes = result, args
    return f

bind('GDALAllRegister', None)()
driver = bind('GDALGetDriverByName', P, S)(b'MEM')
create = bind('GDALCreate', P, P, S, I, I, I, I, P)
band = bind('GDALGetRasterBand', P, P, I)
raster_io = bind('GDALRasterIO', I, P,I,I,I,I,I,P,I,I,I,I,I)
sample = bind('GDALRasterInterpolateAtPoint', I, P,D,D,I,C.POINTER(D),C.POINTER(D))
close = bind('GDALClose', I, P)
source = gzip.decompress((generate.DATA/'dyfi-srtm.hgt.gz').read_bytes())
col, row, nx, nz = struct.unpack_from('>4H', source)
pixels = (C.c_int16*(nx*nz))(*struct.unpack_from('>'+str(nx*nz)+'h', source, 8))
ds = create(driver,b'',nx,nz,1,3,None)
b = band(ds,1)
if raster_io(b,1,0,0,nx,nz,pixels,nx,nz,3,0,0):
    raise RuntimeError('GDAL could not read the pinned DEM.')
inc = (ROOT/'src/region_data.inc').read_text()
l,bottom,r,top,step = map(int,re.search(r'demLeft=(-?\d+),demBottom=(-?\d+),demRight=(-?\d+),demTop=(-?\d+),demStep=(\d+)',inc).groups())
dem = list(map(int,re.findall(r'-?\d+',inc.split('int16_t dem[]{',1)[1].split('};',1)[0])))
sections=race_sections.sections()
for stage in sections: stage.load()
clamped, unpatched, worst = 0,0,0
cubic_delta = []
value = D()
for j,z in enumerate(range(bottom,top+1,step)):
    for i,x in enumerate(range(l,r+1,step)):
        u = (generate.LON+(x+generate.ORIGIN[0])/generate.MX+4)*1200-col
        v = (53-generate.LAT-(z+generate.ORIGIN[1])/generate.MZ)*1200-row
        outside = not (0 <= u <= nx-1 and 0 <= v <= nz-1)
        clamped += outside
        px,pz=min(nx-1,max(0,u))+.5,min(nz-1,max(0,v))+.5
        if sample(b,px,pz,1,C.byref(value),None): raise RuntimeError('GDAL bilinear sample')
        base = value.value
        h = base
        for stage in sections: h=stage.height(x,z,h)
        if outside and all(not (q.raster_bounds()[0]<x<q.raster_bounds()[2] and
                                q.raster_bounds()[1]<z<q.raster_bounds()[3]) for q in sections):
            unpatched+=1
        worst=max(worst,abs(dem[j*((r-l)//step+1)+i]*.25-h))
        if not outside:
            if sample(b,px,pz,2,C.byref(value),None):raise RuntimeError('GDAL cubic sample')
            cubic_delta.append(abs(base-value.value))
close(ds)
cubic_delta.sort()
print('GDAL',bind('GDALVersionInfo',S,S)(b'RELEASE_NAME').decode())
print('nodes',len(dem),'base crop clamped',clamped,'outside all venue bounds',unpatched,'worst bilinear versus packed metres',worst)
print('cubic vs bilinear inside crop n',len(cubic_delta),'p95',cubic_delta[int(len(cubic_delta)*.95)],'max',cubic_delta[-1])

if clamped or worst > .125001:
    raise SystemExit('Compiled elevation exceeds source coverage or storage precision.')
