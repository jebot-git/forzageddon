#!/usr/bin/env python3
"""Build the offline Dyfi road graph and rendering data from the bundled ODbL extract."""
from collections import defaultdict
from heapq import heappop, heappush
from pathlib import Path
import gzip, json, math, struct

ROOT=Path(__file__).resolve().parents[2]
DATA=ROOT/'data/region'
LAT=52.65
MX=111320*math.cos(math.radians(LAT)); MZ=111195
LON=-3.8428724
# Foundry is placed in a road-free hillside pocket; road coordinates retain metric scale.
ORIGIN=(-3503,2506.6)
ROAD_CLASS={'trunk':5.0,'primary':4.8,'secondary':4.2,'tertiary':3.7,'unclassified':3.15,
            'residential':3.0,'living_street':2.8,'service':2.65,'track':2.85}
UNPAVED={'gravel','fine_gravel','compacted','unpaved','dirt','earth','ground','grass','mud','woodchips','pebblestone'}


def project(lon,lat):
    return (round((lon-LON)*MX-ORIGIN[0],1),round((lat-LAT)*MZ-ORIGIN[1],1))


def line_distance(p,a,b):
    dx,dz=b[0]-a[0],b[1]-a[1]
    t=max(0,min(1,((p[0]-a[0])*dx+(p[1]-a[1])*dz)/max(.000001,dx*dx+dz*dz)))
    return math.hypot(p[0]-a[0]-t*dx,p[1]-a[1]-t*dz)


def simplify(ids,coords,tolerance=1.1):
    if len(ids)<3:return ids
    p,q=coords[ids[0]],coords[ids[-1]]
    dist,index=max((line_distance(coords[v],p,q),i) for i,v in enumerate(ids[1:-1],1))
    if dist<tolerance:return [ids[0],ids[-1]]
    return simplify(ids[:index+1],coords,tolerance)[:-1]+simplify(ids[index:],coords,tolerance)


def graph(data):
    coords={i:project(lon,lat)for i,lon,lat in data['nodes']}
    l,b,r,t=data['bounds'];ll=project(l,b);ur=project(r,t)
    runs=[]
    for wid,ids,tags in data['ways']:
        typ=tags.get('highway')
        if typ not in ROAD_CLASS or tags.get('area')=='yes':continue
        if typ=='service' and (tags.get('access')=='private' or tags.get('service') in ('driveway','parking_aisle','drive-through')):continue
        if tags.get('tunnel')=='yes':continue
        run=[]
        for i in ids+[None]:
            if i is not None and ll[0]<=coords[i][0]<=ur[0] and ll[1]<=coords[i][1]<=ur[1]:
                if not run or coords[run[-1]]!=coords[i]:run.append(i)
                continue
            if len(run)>1:runs.append((wid,run,tags))
            run=[]
    neighbors=defaultdict(set)
    for _,run,_ in runs:
        for i,j in zip(run,run[1:]):neighbors[i].add(j);neighbors[j].add(i)
    largest=set()
    unseen=set(neighbors)
    while unseen:
        group={unseen.pop()};stack=list(group)
        while stack:
            for j in neighbors[stack.pop()]:
                if j in unseen:unseen.remove(j);group.add(j);stack.append(j)
        if len(group)>len(largest):largest=group
    edges=[];adj=defaultdict(list)
    for wid,run,tags in runs:
        if run[0] not in largest:continue
        surface=tags.get('surface','')
        gravel=surface in UNPAVED or (tags.get('highway')=='track' and surface not in ('asphalt','concrete','paved'))
        typ=tags['highway'];width=ROAD_CLASS[typ]
        start=0
        for end in range(1,len(run)):
            if end+1<len(run) and len(neighbors[run[end]])==2:continue
            ids=simplify(run[start:end+1],coords); start=end
            length=sum(math.dist(coords[i],coords[j])for i,j in zip(ids,ids[1:]))
            if length<.1:continue
            a,b=ids[0],ids[-1];index=len(edges)
            edges.append((wid,ids,gravel,width,length,typ))
            adj[a].append((b,index));adj[b].append((a,index))
    return coords,edges,adj,ll,ur


def shortest(adj,edges,start,end,exclude=-1,mode='any'):
    queue=[(0,start)];distance={start:0};parent={}
    while queue:
        cost,a=heappop(queue)
        if cost!=distance[a]:continue
        if a==end:break
        for b,k in adj[a]:
            if k==exclude:continue
            e=edges[k]
            if mode=='asphalt' and e[2]:continue
            if mode=='gravel' and not e[2]:continue
            new=cost+e[4]
            if new<distance.get(b,float('inf')):
                distance[b]=new;parent[b]=(a,k);heappush(queue,(new,b))
    if end not in distance:return None
    ids=[]
    while end!=start:
        a,k=parent[end];ids.append((k,edges[k][1][0]!=a));end=a
    return list(reversed(ids))


def route_geometry(route,edges,coords):
    points=[]
    for index,rev in route:
        ids=edges[index][1]
        if rev:ids=ids[::-1]
        pts=[coords[i] for i in ids]
        if points and points[-1]!=pts[0]:raise ValueError('Disconnected route')
        points.extend(pts[1:] if points else pts)
    return points


def build():
    data=json.loads(gzip.decompress((DATA/'dyfi-osm.json.gz').read_bytes()))
    coords,edges,adj,ll,ur=graph(data)
    tables=[]
    def table(type_name,name,rows):
        tables.append('static constexpr '+type_name+' '+name+'[]{\n'+',\n'.join('    '+','.join(rows[i:i+7])for i in range(0,len(rows),7))+'\n};')
    def pair(p):return '{%d,%d}'%(round(p[0]*10),round(p[1]*10))
    def quoted(s):return json.dumps(s,ensure_ascii=False)
    points=[];roads=[]
    for wid,ids,gravel,w,length,kind in edges:
        roads.append('{%d,%d,%d,%d,%d}'%(len(points),len(ids),round(w*100),gravel,wid))
        points.extend(pair(coords[i]) for i in ids)
    table('RawPoint','mapPoints',points);table('RawRoad','mapRoads',roads)
    bridges=sorted(wid for wid,ids,tags in data['ways'] if tags.get('bridge')=='yes' and tags.get('highway') in ROAD_CLASS)
    table('uint64_t','bridgeWays',[str(wid) for wid in bridges])
    # Pin starts to stable OSM topology; traverse the shortest alternative
    # asphalt arc back to the same start, or a connected gravel-only itinerary.
    events=[]
    for name,way,first,last in [
            ('Pantperthog Valley Run',706495283,12219587353,691864585),
            ('Corris Town Circuit',1584154047,30260314,30260317),
            ('Corris Uchaf Loop',410654116,1399012638,920873697),
            ('Tal-y-llyn Pass',622833491,1179525927,30260429)]:
        start_index=next(i for i,e in enumerate(edges) if (e[0],e[1][0],e[1][-1])==(way,first,last))
        e=edges[start_index]
        alternative=shortest(adj,edges,e[1][-1],e[1][0],start_index,'asphalt')
        if not alternative:raise ValueError('Missing closed road circuit '+name)
        events.append((name,True,[(start_index,False)]+alternative))
    for name,a,b in [('Ceinws Forest Stage',2444111259,2444111514),('Glyn Forest Traverse',1743960325,1742003285),('Corris Slate Climb',920871006,10816391920)]:
        path=shortest(adj,edges,a,b,mode='gravel')
        if not path:raise ValueError('Missing gravel stage '+name)
        events.append((name,False,path))
    route_links=[];event_rows=[]
    for name,closed,path in events:
        line=route_geometry(path,edges,coords)
        if closed!=(line[0]==line[-1]):raise ValueError('Incorrect event topology')
        event_rows.append('{%s,%d,%d,%d}'%(quoted(name),closed,len(route_links),len(path)))
        route_links.extend(str((-1 if rev else 1)*(idx+1)) for idx,rev in path)
    table('int','eventLinks',route_links);table('RawEvent','mapEvents',event_rows)
    places=[]
    for i,name,kind in sorted(data['places'],key=lambda x:x[1]):
        p=coords[i]
        # Pick an interior point on an asphalt road close to the mapped centre.
        options=[]
        for k,(_,ids,gravel,w,length,typ) in enumerate(edges):
            if gravel or length<22:continue
            for j in range(len(ids)-1):
                a,b=(coords[v]for v in ids[j:j+2]);mid=tuple((u+v)/2 for u,v in zip(a,b))
                if math.dist(a,b)>2:options.append((math.dist(mid,p)+(8 if typ=='trunk' else 0),k,j))
        _,k,j=min(options)
        places.append('{%s,%s,%d,%d}'%(quoted(name),pair(p),k,j))
    table('RawPlace','mapPlaces',places)
    buildings=[]
    for wid,ids,tags in data['ways']:
        if not tags.get('building') or tags['building'] in ('no','roof','ruins') or len(ids)<4:continue
        vs=[coords[i] for i in ids]
        # Every collider is the solid rectangular building actually drawn.
        x,z=zip(*vs);cx,cz=(max(x)+min(x))/2,(max(z)+min(z))/2
        if not(ll[0]<cx<ur[0] and ll[1]<cz<ur[1]):continue
        w,d=(max(x)-min(x))*.79,(max(z)-min(z))*.79
        if min(w,d)<2.5 or max(w,d)>120:continue
        try:h=float(tags.get('height','').split()[0])
        except (ValueError,IndexError):
            try:h=float(tags['building:levels'])*2.7+.3
            except (KeyError,ValueError):h=4+(wid%13)*.15
        buildings.append('{%s,%d,%d,%d,%d}'%(pair((cx,cz)),round(w*10),round(d*10),round(min(19,max(2.6,h))*10),wid%251))
    table('RawBuilding','mapBuildings',buildings)
    # Sample actual river and forest alignments for coarse landscape detailing.
    streams=[];water=[]
    for wid,ids,tags in data['ways']:
        if tags.get('waterway') not in ('river','stream'):continue
        subset=[]
        def emit():
            if len(subset)<2:return
            pts=simplify(subset,coords,3.5)
            streams.append('{%d,%d,%d}'%(len(water),len(pts),35 if tags['waterway']=='river' else 8))
            water.extend(pair(coords[i])for i in pts)
        for i in ids+[None]:
            if i is not None and ll[0]<coords[i][0]<ur[0] and ll[1]<coords[i][1]<ur[1]:subset.append(i)
            else:emit();subset=[]
    table('RawPoint','waterPoints',water);table('RawStream','mapStreams',streams)
    # The DEM grid is independent from the ODbL database and retains metres.
    raw=gzip.decompress((DATA/'dyfi-srtm.hgt.gz').read_bytes())
    col,row,nx,nz=struct.unpack_from('>4H',raw);samples=struct.unpack_from('>'+str(nx*nz)+'h',raw,8)
    def elevation(x,z):
        u=(LON+(x+ORIGIN[0])/MX+4)*1200-col;v=(53-LAT-(z+ORIGIN[1])/MZ)*1200-row
        a=min(nx-2,max(0,int(u)));b=min(nz-2,max(0,int(v)))
        u=min(1,max(0,u-a));v=min(1,max(0,v-b))
        e=[samples[(b+dz)*nx+a+dx] for dz,dx in ((0,0),(0,1),(1,0),(1,1))]
        if min(e)<-100: raise ValueError('Elevation void in the drivable extract')
        return (1-v)*((1-u)*e[0]+u*e[1])+v*((1-u)*e[2]+u*e[3])
    minx,minz,maxx,maxz=-512,-7168,7936,2048;step=64
    # Rasterize mapped closed woodland ways at 32 m; a one-bit mask keeps the
    # offline vegetation distribution small enough for standalone headsets.
    wood_step=32
    width=(maxx-minx)//wood_step;rows=(maxz-minz)//wood_step
    woodland=bytearray((width*rows+7)//8)
    for _,ids,tags in data['ways']:
        if not (tags.get('natural')=='wood' or tags.get('landuse')=='forest') or ids[0]!=ids[-1]:continue
        vs=[coords[i] for i in ids]
        bottom=min(p[1] for p in vs);top=max(p[1] for p in vs)
        for j in range(max(0,math.ceil((bottom-minz)/wood_step-.5)),min(rows,math.ceil((top-minz)/wood_step-.5))):
            z=minz+(j+.5)*wood_step
            hits=sorted(a[0]+(z-a[1])/(b[1]-a[1])*(b[0]-a[0])
                        for a,b in zip(vs,vs[1:]) if (a[1]<=z<b[1]) or (b[1]<=z<a[1]))
            for start,end in zip(hits[::2],hits[1::2]):
                for i in range(max(0,math.ceil((start-minx)/wood_step-.5)),min(width,math.ceil((end-minx)/wood_step-.5))):
                    idx=j*width+i; woodland[idx//8]|=1<<(idx%8)
    table('uint8_t','woodland',[str(v) for v in woodland])
    heights=[str(round(elevation(x,z)*4)) for z in range(minz,maxz+1,step)for x in range(minx,maxx+1,step)]
    tables.append(f'static constexpr int demLeft={minx},demBottom={minz},demRight={maxx},demTop={maxz},demStep={step};')
    table('int16_t','dem',heights)
    tables.append('static constexpr RawPoint connectorEnd='+pair(coords[1259461757])+';')
    (ROOT/'src/region_data.inc').write_text('// Generated by tools/region/generate.py. OSM geometry © OpenStreetMap contributors (ODbL 1.0).\n// Heights are NASA/USGS SRTM. See data/region/README.md.\n'+'\n'.join(tables)+'\n')
    print(len(edges),'connected links;',len(points),'vertices;',round(sum(e[4]for e in edges)/1000,1),'km;',len(buildings),'building sites;',len(events),'events')


if __name__=='__main__':build()
