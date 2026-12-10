# Dyfi Forest, Wales

The game uses a metric road network and terrain from the Dyfi valley. The road extract covers 52.61°–52.69° N and 3.89°–3.78° W. Terrain extends past the road network to the edge of an 8.448 × 9.216 km playable region. Cinder Vale is the original fictional starting district. Its exit joins an OpenStreetMap road node west of Corris Uchaf. The seven regional course itineraries and seven service locations are game designs.

## OpenStreetMap

Roads, building locations, waterways, wooded areas and settlement names © OpenStreetMap contributors. The adapted database in `dyfi-osm.json.gz` and the OSM-derived geometry, woodland mask, and indexes in `src/region_data.inc` are available under the Open Database License 1.0. The complete generated table accompanies desktop and Quest builds. The project includes the ODbL text. [OpenStreetMap copyright and attribution](https://www.openstreetmap.org/copyright) · [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/)

On 10 December 2026 the project retrieved the bounding box through the OSM read API. The raw XML SHA-256 is `00552f5e37a7861f3a10286672ebacff12ddd3c94203fe5c669d35e82c92af5d`. Upstream data changes as contributors edit the map. The pinned extract preserves original node and way IDs, coordinates and relevant tags, with contributor metadata omitted. [Source bounding box](https://api.openstreetmap.org/api/0.6/map?bbox=-3.89,52.61,-3.78,52.69)

The generator retains the largest connected component of drivable road classes. It removes private service roads, driveways, parking aisles and mapped tunnels, and simplifies links with a 1.1 m tolerance. Road widths use class defaults with game-scale passing clearance. Track and surface tags select gravel or asphalt. Closed woodland polygons and mapped forest ways locate stands of conifers and broadleaf trees. Planted trackside stands, reeds and boulders are additional game scenery. Buildings occupy simplified axis-aligned mapped footprints. Ways tagged as bridges carry roadside parapets, and every roadway crossing stays above the simulated waterbed. The course names, starting grids, races, roadside structures and race service areas are fictional.

The 786 OSM graph links cover 237.8 km. Four loops use continuous paved links through Pantperthog, Corris, Corris Uchaf and Tal-y-llyn. Three point-to-point events use gravel forest tracks at Ceinws, Glyn and Corris. The starter connector adds a further 87 m of road from the original district boundary to the regional graph.

## SRTM elevation

Terrain uses NASA/USGS Shuttle Radar Topography Mission three-arc-second elevation data. Source tile `N52W004.hgt` contains 1,201 × 1,201 signed big-endian height samples in metres. The downloaded ZIP SHA-256 is `00775d24e5489415706705cde19de71b50f0ede7a92335685231e9872381924d`. The shipped crop keeps 195 × 152 source samples, starting at column 100 and row 342. A four-value unsigned big-endian header gives those offsets and dimensions. [USGS SRTM archive](https://www.usgs.gov/centers/eros/science/usgs-eros-archive-digital-elevation-shuttle-radar-topography-mission-srtm) · [Source tile mirror](https://srtm.kurviger.de/SRTM3/Eurasia/N52W004.hgt.zip)

The projection is local equirectangular in metres around 52.65° N, with east along +X and north along +Z. Offline bilinear interpolation stores a 64 m elevation lattice quantized to 0.25 m. The ground uses a 32 m lattice with extra 12 m seam coordinates around the old district. Along graded roads the mesh refines to 4 m. Tyres and rendered road polygons use the same planar triangles. The valley retains its relative relief. The starting district uses a local height datum and a 265 m transition around its legacy boundary. Graph-based cut and fill grading limits road-axis slope and levels carriageways. A bilinear earthwork field adjusts the surrounding hillside across a 35–108 m radius, then a 7 m verge blends into each carriageway.

The river and stream centerlines come from OpenStreetMap. Water width, depth, bank shape and current speed are authored simulation values. A shaped cross section gives large channels up to 2.45 m depth and streams up to 0.50 m. The flow follows the mapped waterway direction, and a monotonic elevation fit removes local uphill DEM noise within each mapped way. Vehicles can drive into the bed and encounter the water surface above it.

## Rebuild

The runtime and default rebuild work offline. Generate the runtime source from the two included snapshots with Python 3.

```sh
python3 tools/region/generate.py
```

With the upstream OSM XML and SRTM ZIP available locally, recreate both source snapshots and then the runtime data.

```sh
python3 tools/region/extract.py dyfi.osm N52W004.hgt.zip
python3 tools/region/generate.py
```

The `forza_region` test checks road connectivity, course topology, grip, service locations, seam continuity, the single-layer road/terrain partition, canopy normals, and agreement between water depth, riverbed contact and visible elevation.
