"""Fit the bundled Cardiff OSM streets and block footprints into the eastern map."""
import gzip
import json
import math


def add_city(snapshot, coords, edges):
    city = json.loads(gzip.decompress(snapshot.read_bytes()))
    # Keep city node IDs in a separate namespace from the other Welsh venues.
    key = lambda node: ('Cardiff', node)
    for node, lon, lat in city['nodes']:
        coords[key(node)] = (round(9650 + (lon + 3.1775) * 69300 * .76, 1),
                             round(210 + (lat - 51.483) * 111195 * .76, 1))

    prior_nodes = {ids[end] for _,ids,*_ in edges for end in (0,-1)
                   if 6800 < coords[ids[end]][0] < 7900 and -1000 < coords[ids[end]][1] < 1400}
    offset = len(edges)
    city_nodes = set()
    for way, nodes, width, street in city['roads']:
        line = [key(node) for node in nodes]
        length = sum(math.dist(coords[a], coords[b]) for a,b in zip(line,line[1:]))
        edges.append((way,line,False,width,length,'city'))
        city_nodes.update([line[0],line[-1]])
    _, a, b = min((math.dist(coords[a],coords[b]),a,b) for a in prior_nodes for b in city_nodes)
    edges.append((0,[a,b],False,5.0,math.dist(coords[a],coords[b]),'approach'))

    courses = []
    for row in city['courses']:
        path = [(offset+abs(k)-1,k<0) for k in row['links']]
        courses.append((row['name'],row['kind'],path,0,0))
    return courses, city['buildings'], city['landcover']


def height(x, z, original):
    # Cardiff lies on the Taff floodplain. Blend the city bed out into the
    # valley over 320 metres, preserving the existing terrain outside it.
    distance = math.hypot(max(8600-x,0,x-10710), max(-900-z,0,z-1320))
    t = min(1,distance/320)
    blend = t*t*(3-2*t)
    return (235 + (z-210)*.005)*(1-blend) + original*blend
