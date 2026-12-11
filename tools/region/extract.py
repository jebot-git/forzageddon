#!/usr/bin/env python3
"""Create redistributable, metadata-free sources from an OSM XML map and SRTM3 HGT."""
import argparse
import gzip
import json
from pathlib import Path
import struct
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[2]
TAGS = ('highway name surface tracktype service access motor_vehicle building building:levels height '
           'place waterway landuse natural bridge tunnel layer area ref'.split())
ROADS = set('trunk primary secondary tertiary unclassified residential track service living_street'.split())


def osm_extract(xml):
    root = ET.parse(xml).getroot()
    bounds = root.find('bounds')
    bbox = [float(bounds.attrib[k]) for k in ('minlon', 'minlat', 'maxlon', 'maxlat')]
    ways, used, places = [], set(), []
    for way in root.iter('way'):
        all_tags = {t.attrib['k']: t.attrib['v'] for t in way.iter('tag')}
        tags = {k: all_tags[k] for k in TAGS if k in all_tags}
        if not (tags.get('highway') in ROADS or tags.get('building')
                or tags.get('waterway') in ('river', 'stream')
                or tags.get('natural') == 'wood' or tags.get('landuse') == 'forest'):
            continue
        nodes = [int(n.attrib['ref']) for n in way.iter('nd')]
        ways.append([int(way.attrib['id']), nodes, tags])
        used.update(nodes)
    nodes = []
    for node in root.iter('node'):
        i = int(node.attrib['id'])
        tags = {t.attrib['k']: t.attrib['v'] for t in node.iter('tag')}
        if tags.get('place') in ('village', 'hamlet') and tags.get('name'):
            places.append([i, tags['name'], tags['place']])
            used.add(i)
        if i in used:
            nodes.append([i, float(node.attrib['lon']), float(node.attrib['lat'])])
    return json.dumps(dict(bounds=bbox, nodes=nodes, ways=ways, places=places),
                      ensure_ascii=False, separators=(',', ':')).encode()


def elevation_extract(archive):
    # Full playable rectangle including the Welsh venue approaches. Keep both
    # neighbours needed for bilinear interpolation at the extreme map edges.
    col, row, width, height = 35, 370, 298, 102
    with zipfile.ZipFile(archive) as source:
        payload = source.read('N52W004.hgt')
    if len(payload) != 1201*1201*2:
        raise ValueError('Expected 1201 × 1201 signed big-endian SRTM3 samples')
    crop = bytearray(struct.pack('>4H', col, row, width, height))
    for j in range(height):
        offset = 2*((row+j)*1201+col)
        crop.extend(payload[offset:offset+width*2])
    return crop


if __name__ == '__main__':
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument('osm_xml', type=Path)
    args.add_argument('hgt_zip', type=Path)
    args.add_argument('--out', type=Path, default=ROOT/'data/region')
    config=args.parse_args()
    config.out.mkdir(parents=True, exist_ok=True)
    for name,payload in [('dyfi-osm.json.gz',osm_extract(config.osm_xml)),
                         ('dyfi-srtm.hgt.gz',elevation_extract(config.hgt_zip))]:
        (config.out/name).write_bytes(gzip.compress(payload,mtime=0))
