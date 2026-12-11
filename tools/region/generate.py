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


def shortest(adj,edges,start,end,excluded=frozenset(),mode='any'):
    queue=[(0,start)];distance={start:0};parent={}
    while queue:
        cost,a=heappop(queue)
        if cost!=distance[a]:continue
        if a==end:break
        for b,k in adj[a]:
            if k in excluded:continue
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
    bridges=sorted(wid for wid,ids,tags in data['ways'] if tags.get('bridge')=='yes' and tags.get('highway') in ROAD_CLASS)
    table('uint64_t','bridgeWays',[str(wid) for wid in bridges])
    # Use stable OSM topology for course definitions and reserve every link
    # once. Junction crossings remain possible on the public road network.
    link_by_nodes={(way,ids[0],ids[-1]):(i,False)
                   for i,(way,ids,*_) in enumerate(edges)}
    link_by_nodes.update({(way,ids[-1],ids[0]):(i,True)
                          for i,(way,ids,*_) in enumerate(edges)})
    def link(way,a,b):
        return link_by_nodes[way,a,b]
    # The 2007 organizer map follows both OSM ways in this order where
    # the stage crosses the bundled extract.
    pant_nodes=(2444111831,2444122883,2444122888,2444111956,
                2444112005,2444111794,2444111911,2444111817)
    pant_ways=(312133654,312133654,312133654,312133654,236378665,236378665,312133654)
    pant=[link(way,a,b) for way,a,b in zip(pant_ways,pant_nodes,pant_nodes[1:])]
    rally=[('Pantperthog 2007 Section','Rally',pant,0,0)]
    # Bulldog Rally 2007 SS2, J9 through J12. Trim the ends where
    # the 1998 route uses nearby roads on the same hillside.
    dyfi07=[link(162592360,1744548761,1744548300),
            link(162592361,1744548300,1744548626),
            link(162592362,1744548626,1744548344),
            link(162592354,1744548344,2443322681)]
    rally.append(('Dyfi Main 2007 Section','Rally',dyfi07,125,80))
    # Section matched to the stage plan on page 22 of the organizer's press
    # book. Ordered way nodes preserve the historic alignment at junctions.
    dyfi_nodes=(2443322529,2443322596,1373741657,2443322711,2443322725,1744548761)
    dyfi=[link(236291391,a,b) for a,b in zip(dyfi_nodes,dyfi_nodes[1:])]
    rally.append(('Dyfi Main 1998 Section','Rally',dyfi,0,0))

    reserved={i for _,_,path,_,_ in rally for i,_ in path}
    circuits=[]
    for name,way,a,b,mode in [
            ('Pantperthog Valley Run',706495283,12219587353,691864585,'asphalt'),
            ('Corris Uchaf Loop',1215102345,920871144,30260338,'asphalt'),
            ('Tal-y-llyn Pass',622833491,1179525927,30260429,'asphalt'),
            ('North Forest Circuit',1163038096,10816392143,10816392244,'gravel')]:
        start=link(way,a,b)
        if start[0] in reserved:raise ValueError('Circuit grid overlaps another route: '+name)
        alternative=shortest(adj,edges,b,a,reserved|{start[0]},mode)
        if not alternative:raise ValueError('Missing independent closed circuit '+name)
        path=[start]+alternative
        reserved.update(i for i,_ in path)
        circuits.append((name,'Circuit',path,0,0))
    # Keep Corris Uchaf and Tal-y-llyn on their original selector slots.
    events=[circuits[0],circuits[3],circuits[1],circuits[2],rally[0],rally[1],None,rally[2]]
    # Keep the existing regional indices and append courses on unused links.
    for name,way,a,b,mode in [
            ('Corris Village Circuit',92016338,1399012561,1068923501,'asphalt'),
            ('West Forest Circuit',399108478,8744037231,4018492620,'gravel')]:
        start=link(way,a,b)
        alternative=shortest(adj,edges,b,a,reserved|{start[0]},mode)
        if start[0] in reserved or not alternative:raise ValueError('Missing independent closed circuit '+name)
        path=[start]+alternative
        reserved.update(i for i,_ in path)
        events.append((name,'Circuit',path,0,0))
    events.extend([None,None])  # Rally selector slots populated from the external stages.
    drag=[link(23582598,255377031,255377036)]
    sprint=shortest(adj,edges,3623809607,10056166045,reserved,'asphalt')
    if not sprint:raise ValueError('Missing independent time attack')
    events.extend([('Dulas Straight Drag','Drag',drag,924,188),('West Ridge Time Attack','TimeAttack',sprint,0,0)])
    from race_sections import sections,add_roads
    venues=sections()
    starter,decks,level_decks=add_roads(venues,coords,edges,events)
    tables.append(f'static constexpr unsigned starterRallyIndex={starter};')
    table('RawVenue','stageVenues',[
        '{%s,{%d,%d,%d,%d},RadioRegion::%s}'%(quoted(v.name.rsplit(' ',2)[0]),*v.raster_bounds(),v.radio_region)
        for v in venues])
    table('unsigned','mappedDeckRoads',[str(k) for k in sorted(decks)])
    import cardiff
    first_city=len(edges)
    city_events,city_buildings,city_cover=cardiff.add_city(DATA/'cardiff.json.gz',coords,edges)
    tables.append(f'static constexpr unsigned firstCityRoad={first_city},endCityRoad={len(edges)-1};')
    tables.append('static constexpr int cityLeft=%d,cityBottom=%d,cityCols=%d,cityRows=%d;'%
                  tuple(city_cover[k] for k in ('x','z','cols','rows')))
    table('uint8_t','cityBlocks',list(map(str,city_cover['bits'])))
    points=[];roads=[]
    for wid,ids,gravel,w,length,kind in edges:
        fields=[len(points),len(ids),round(w*100),int(gravel),wid]
        if len(roads) in level_decks:fields.append(1)
        roads.append('{'+','.join(map(str,fields))+'}')
        points.extend(pair(coords[i]) for i in ids)
    table('RawPoint','mapPoints',points);table('RawRoad','mapRoads',roads)
    route_links=[];event_rows=[];used=set()
    for name,kind,path,head,tail in events+city_events:
        line=route_geometry(path,edges,coords)
        closed=kind in ('Circuit','Urban','Drift')
        route_ids={idx for idx,_ in path}
        if closed!=(line[0]==line[-1]):raise ValueError('Incorrect event topology: '+name)
        if len(route_ids)!=len(path) or route_ids&used:raise ValueError('Shared event road links: '+name)
        minimum={'Circuit':450,'Rally':2000,'Drag':140,'TimeAttack':450,'Urban':650,'Drift':650}[kind]
        if sum(math.dist(a,b) for a,b in zip(line,line[1:]))<=head+tail+minimum:
            raise ValueError('Event is too short: '+name)
        used.update(route_ids)
        event_rows.append('{%s,RegionEvent::%s,%d,%d,%d,%d}'%(quoted(name),kind,len(route_links),len(path),head,tail))
        route_links.extend(str((-1 if rev else 1)*(idx+1)) for idx,rev in path)
    table('int','eventLinks',route_links);table('RawEvent','mapEvents',event_rows[:len(events)])
    table('RawEvent','cityEvents',event_rows[len(events):])

    # These separate score-attack locations start midway along straight mapped
    # segments so traffic and breakable targets have room beyond the grid.
    score_sites=[]
    for name,way,a,b in [
            ('Dyfi Valley Crash Trial',120667951,1352468125,9312737261),
            ('Glyn Valley Burnout',162286555,1742003451,1742003440),
            ('West Pass Burnout',102213359,1179600997,549494435),
            ('Aberllefenni Crash Trial',23582598,255377036,1269500562),
            ('Dulas Valley Burnout',111422371,1269499691,1269498864),
            ('Llanwrin Crash Trial',1215104433,12749077946,269497673)]:
        i,j=next((i,j) for i,(w,ids,*_) in enumerate(edges) if w==way
                 for j,(u,v) in enumerate(zip(ids,ids[1:])) if (u,v)==(a,b))
        if i in used or math.dist(coords[a],coords[b])<85 or edges[i][2]:
            raise ValueError('Score attack requires a clear paved straight: '+name)
        score_sites.append('{%s,%d,%d}'%(quoted(name),i,j))
    table('RawScoreSite','mapScoreSites',score_sites)
    places=[]
    for i,name,kind in sorted(data['places'],key=lambda x:x[1]):
        p=coords[i]
        # Pick an interior point on an asphalt road close to the mapped centre.
        options=[]
        for k,(_,ids,gravel,w,length,typ) in enumerate(edges):
            if gravel or length<22 or not edges[k][0]:continue
            for j in range(len(ids)-1):
                a,b=(coords[v]for v in ids[j:j+2]);mid=tuple((u+v)/2 for u,v in zip(a,b))
                if math.dist(a,b)>2:options.append((math.dist(mid,p)+(8 if typ=='trunk' else 0),k,j))
        _,k,j=min(options)
        places.append('{%s,%s,%d,%d}'%(quoted(name),pair(p),k,j))
    for name,p in [('Cardiff City Centre',(9530,95))]:
        options=[(math.dist(p,coords[ids[j]]),k,j) for k,(_,ids,_,_,_,typ) in enumerate(edges)
                 if typ=='city' for j in range(len(ids)-1) if math.dist(coords[ids[j]],coords[ids[j+1]])>24]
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
    buildings.extend('{%s,%d,%d,%d,-1}'%(pair((x,z)),round(w*10),round(d*10),round(h*10))
                     for _,x,z,w,d,h in city_buildings)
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
        if not (0 <= u <= nx-1 and 0 <= v <= nz-1):
            raise ValueError(f"SRTM crop misses world point ({x}, {z})")
        a=min(nx-2,int(u));b=min(nz-2,int(v))
        u-=a;v-=b
        e=[samples[(b+dz)*nx+a+dx] for dz,dx in ((0,0),(0,1),(1,0),(1,1))]
        if min(e)<-100: raise ValueError('Elevation void in the drivable extract')
        return (1-v)*((1-u)*e[0]+u*e[1])+v*((1-u)*e[2]+u*e[3])
    minx,minz,maxx,maxz=-512,-7168,7936,2048;step=64
    minx=min(minx,*(math.floor(v.raster_bounds()[0]/256)*256 for v in venues))
    maxx=max(maxx,*(math.ceil(v.raster_bounds()[2]/256)*256 for v in venues))
    maxz=max(maxz,*(math.ceil(v.raster_bounds()[3]/256)*256 for v in venues))
    for venue in venues:venue.load()
    def terrain(x,z):
        height=elevation(x,z)
        for venue in venues:height=venue.height(x,z,height)
        return cardiff.height(x,z,height)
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
    import race_landcover
    race_landcover.apply(venues,minx,minz,width,rows,woodland,table)
    table('uint8_t','woodland',[str(v) for v in woodland])
    heights=[str(round(terrain(x,z)*4)) for z in range(minz,maxz+1,step)for x in range(minx,maxx+1,step)]
    tables.append(f'static constexpr int demLeft={minx},demBottom={minz},demRight={maxx},demTop={maxz},demStep={step};')
    table('int16_t','dem',heights)
    tables.append('static constexpr RawPoint connectorEnd='+pair(coords[1259461757])+';')
    (ROOT/'src/region_data.inc').write_text('// Generated by tools/region/generate.py. OSM geometry © OpenStreetMap contributors (ODbL 1.0).\n// Heights: USGS SRTM and Mapzen Terrain Tiles. Modified ESA WorldCover 2021 land cover (CC BY 4.0). See data/region/README.md.\n'+'\n'.join(tables)+'\n')
    print(len(edges),'connected links;',len(points),'vertices;',round(sum(e[4]for e in edges)/1000,1),'km;',len(buildings),'building sites;',len(events),'events')


if __name__=='__main__':build()
