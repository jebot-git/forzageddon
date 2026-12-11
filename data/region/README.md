# Welsh rally region

The game uses a metric road network and terrain from the Dyfi valley. The road extract covers 52.61°–52.69° N and 3.89°–3.78° W. The original Dyfi area spans 8.448 × 9.216 km. Additional Welsh venues extend the playable region east and west. Cinder Vale is the original fictional starting district. Its exit joins an OpenStreetMap road node west of Corris Uchaf. The event catalogue spans seven circuits, seven rally stages, seven score attacks, a drag sprint, a time attack, a ramp trial, two urban pursuit courses and two drift courses. Eight service locations include the Foundry and Cardiff City Centre.

## OpenStreetMap

Roads, building locations, waterways, wooded areas and settlement names © OpenStreetMap contributors. The adapted databases in `dyfi-osm.json.gz` and `cardiff.json.gz` and the OSM-derived geometry, woodland mask, and indexes in `src/region_data.inc` are available under the Open Database License 1.0. The complete generated table accompanies desktop and Quest builds. The project includes the ODbL text. [OpenStreetMap copyright and attribution](https://www.openstreetmap.org/copyright) · [Open Database License 1.0](https://opendatacommons.org/licenses/odbl/1-0/)

On 10 December 2026 the project retrieved the bounding box through the OSM read API. The raw XML SHA-256 is `00552f5e37a7861f3a10286672ebacff12ddd3c94203fe5c669d35e82c92af5d`. Upstream data changes as contributors edit the map. The pinned extract preserves original node and way IDs, coordinates and relevant tags, with contributor metadata omitted. [Source bounding box](https://api.openstreetmap.org/api/0.6/map?bbox=-3.89,52.61,-3.78,52.69)

The generator retains the largest connected component of drivable road classes. It removes private service roads, driveways, parking aisles and mapped tunnels, and simplifies links with a 1.1 m tolerance. Road widths use class defaults with game-scale passing clearance. Track and surface tags select gravel or asphalt. Closed woodland polygons and mapped forest ways locate stands of conifers and broadleaf trees. Planted trackside stands, reeds and boulders are additional game scenery. Buildings occupy simplified axis-aligned mapped footprints. Ways tagged as bridges carry roadside parapets, and every roadway crossing stays above the simulated waterbed. Starting grids, roadside structures, service areas, and the remaining events are designed for the game.

The original Dyfi road graph covers 237.8 km in 786 links. The expanded graph covers 286.9 km including Cardiff, the other Welsh venues and their approach roads. Circuits and rally stages reserve separate road links. The 514 m paved Corris Uchaf Loop and the 2.72 km gravel North Forest Circuit use cutbacks through separate parts of the network. Timed courses use separate corridors, with a 100 m minimum centreline separation checked during evaluation. The starter connector adds a further 87 m of road from the original district boundary to the regional graph.

The distant rendering archive `assets/terrain/dyfi.rtin` simplifies the same graded road, water and elevation surface for desktop and Quest. The source inputs, attribution and notices below also apply to this generated landscape. Its offline baker includes the ISC notice for Mapbox MARTINI. [Terrain build and error verification](../../docs/terrain-evaluation.md) · [MARTINI notice](../../assets/licenses/MARTINI-ISC.txt)

### Cardiff

The urban district uses 442 connected street links from a Cardiff extract between 51.470–51.496° N and 3.197–3.158° W. The city preserves street bearings and junctions at 76% scale. A fictional paved approach connects it to the eastern side of the game map. A gently inclined city bed blends into the surrounding terrain. The road network connects Cathays and Roath to the civic centre, Castle Street, Westgate Street and the streets around Cardiff Central. [Cardiff on OpenStreetMap](https://www.openstreetmap.org/#map=15/51.483/-3.1775)

`cardiff.json.gz` includes the source node coordinates, OSM way IDs, road widths, streets, signed course links, a 32 m land-cover mask and 5,152 candidate building sections. Similar-height footprints are grouped and sliced into rectangular sections to represent terraced streets and irregular blocks with the native collision primitive. Mapped parks, gardens, pitches and water areas are excluded from the paved block mask. Heights use mapped height or level tags when available, with use-based estimates for the remainder. The runtime excludes footprints that conflict with roads or existing colliders. Flat roofs and tiled facades follow the same walls as their collision geometry. Paved sidewalks and streetlights follow the mapped streets. The district is a game adaptation of OpenStreetMap data, accessed through the read API on 11 December 2026. [OpenStreetMap copyright and attribution](https://www.openstreetmap.org/copyright)

| Game course | Surveyed streets on the lap | Length |
| --- | --- | --- |
| Roath Street Pursuit | Albany Road, Claude Road, City Road and Plasnewydd Road | 1.58 km |
| Richmond Slide | Newport Road, Richmond Road and Salisbury Road | 1.35 km |
| Civic Centre Takedown | Museum Avenue, King Edward VII Avenue and Gorsedd Gardens Road | 1.22 km |
| Cathays Drift | Cathays Terrace, Llantrisant Street and Maindy Road | 0.99 km |

### Welsh venues

Four additional roads keep their orientation, elevation profile and metric scale from the source venue. They are placed beside Dyfi so drivers can discover and reach them in free drive. Approach roads and the transitions between venues are authored. Their full start-to-finish competition distances differ from the playable excerpts. [Races, event maps, OSM source nodes and direction](race-sections/README.md)

Each venue includes a 64 m elevation grid sampled bilinearly from the Skadi HGT tiles N52W004, N52W005 and N53W004. The generator blends the edge of each terrain patch over 256 m. The existing road grader fits a driveable surface to the relief, including the cliff road on Great Orme. To resample the four bundled grids, download the tiles from the Skadi directory in the terrain-tiles-prod bucket and run `python3 tools/region/race_sections.py DIRECTORY_WITH_TILES` before the offline rebuild. [Mapzen Terrain Tiles on AWS](https://registry.opendata.aws/terrain-tiles/) · [Terrain source credits](https://github.com/tilezen/joerd/blob/master/docs/attribution.md)

### Historical rally sections

| In-game stage | Length | Alignment reference |
| --- | ---: | --- |
| Pantperthog 2007 Section | 7.65 km | [Bulldog Rally 2007, SS3 stage plan, PDF page 17](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/2007Safety.pdf#page=17) |
| Dyfi Main 2007 Section | 3.67 km | SS2 junctions 9–12. [Bulldog Rally 2007, SS2 stage plan, PDF page 15](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/2007Safety.pdf#page=15) |
| Dyfi Main 1998 Section | 5.78 km | [Bulldog Rally 1998, stage 6 map, PDF page 22](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/1998Press.pdf#page=22) |

The generator follows ordered node pairs on the bundled OpenStreetMap ways, checked against the organizers' stage plans. The starts and finishes use the continuous portions that fit the game's road extract. Course geometry comes from OpenStreetMap. The historical maps serve as references for the route alignment.

The Pantperthog alignment passes controls 3–7. Its measured intervals between controls 3 and 4, 5 and 6, and 6 and 7 are 1,321 m, 1,220 m and 4,175 m. The road book gives 0.82, 0.76 and 2.63 miles. The 2007 Dyfi section starts on OSM way 162592360, turns onto 162592361, crosses the short link 162592362 and finishes on 162592354. Its grid is 125 m beyond junction 9 and its finish is 80 m before junction 12. [Bulldog Rally 2007 road book](https://www.wssccrally.org.uk/wsscc/uploads/file/Documents/2007RdBk.pdf#page=37)

## SRTM elevation

Terrain uses NASA/USGS Shuttle Radar Topography Mission three-arc-second elevation data. Source tile `N52W004.hgt` contains 1,201 × 1,201 signed big-endian height samples in metres. The downloaded ZIP SHA-256 is `00775d24e5489415706705cde19de71b50f0ede7a92335685231e9872381924d`. The shipped crop keeps 298 × 102 source samples, starting at zero-based column 35 and row 370. This covers the interpolation footprint of all 37,845 output height nodes over the playable rectangle. The generator checks the source bounds before sampling. A four-value unsigned big-endian header gives those offsets and dimensions. [USGS SRTM archive](https://www.usgs.gov/centers/eros/science/usgs-eros-archive-digital-elevation-shuttle-radar-topography-mission-srtm) · [Source tile mirror](https://srtm.kurviger.de/SRTM3/Eurasia/N52W004.hgt.zip)

The projection is local equirectangular in metres around 52.65° N, with east along +X and north along +Z. Offline bilinear interpolation stores a 64 m elevation lattice quantized to 0.25 m. The ground uses a 32 m lattice with extra 12 m seam coordinates around the old district. Along graded roads the mesh refines to 4 m. Tyres and rendered road polygons use the same planar triangles. The valley retains its relative relief. The starting district uses a local height datum and a 265 m transition around its legacy boundary. Graph-based cut and fill grading limits road-axis slope and levels carriageways. A bilinear earthwork field adjusts the surrounding hillside across a 35–108 m radius, then a 7 m verge blends into each carriageway.

The river and stream centerlines come from OpenStreetMap. Water width, depth, bank shape and current speed are authored simulation values. A shaped cross section gives large channels up to 2.45 m depth and streams up to 0.50 m. The flow follows the mapped waterway direction, and a monotonic elevation fit removes local uphill DEM noise within each mapped way. Vehicles can drive into the bed and encounter the water surface above it.

## Rebuild

The runtime and default rebuild work offline. Generate the runtime source from the included road and terrain snapshots with Python 3.

```sh
python3 tools/region/generate.py
```

With the upstream OSM XML and SRTM ZIP available locally, recreate both source snapshots and then the runtime data.

```sh
python3 tools/region/extract.py dyfi.osm N52W004.hgt.zip
python3 tools/region/generate.py
```

The `forza_region` test checks road connectivity, course topology, grip, service locations, seam continuity, the single-layer road/terrain partition, canopy normals, and agreement between water depth, riverbed contact and visible elevation.
