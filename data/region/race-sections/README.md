# Welsh rally road sections

Each TSV preserves a continuous section of a road used in competition, in race direction. The first and last nodes mark the limits of the archived extract. The game can use a shorter stretch. Distances below refer to the road centreline.

| File | Event and stage | First → last OSM node | Length | Reference |
| --- | --- | --- | ---: | --- |
| great-orme.tsv | 2011 Wales Rally GB, SS1/2 Great Orme | 9503202930 → 585215482 | 3,370.11 m | [Contemporary stage guide, p. 61](https://www.docdroid.net/file/download/QDR8UAR/autosport-45-2011-11-10-pdf.pdf#page=61), [2011 stage itinerary](https://www.juwra.com/great_britain_2011_itinerary.html) |
| y-diafol.tsv | 2025 Rali Ceredigion, SS3/6 Y Diafol | 264492379 → 1782978436 | 4,674.13 m | [Organiser's stage map in county traffic order, p. 61](https://www.carmarthenshire.gov.wales/media/yozlrfbc/order-english-2025.pdf#page=61) |
| mydroilyn.tsv | 2025 Rali Ceredigion, SS4/7 Mydroilyn | 9061839830 → 1233438014 | 5,707.44 m | [Organiser's stage map in county traffic order, p. 63](https://www.carmarthenshire.gov.wales/media/yozlrfbc/order-english-2025.pdf#page=63) |
| nant-y-moch.tsv | 2025 Rali Ceredigion, SS9/11 Nant y Moch | 2325961602 → 7537796 | 8,860.39 m | [Organiser's stage map in county traffic order, p. 65](https://www.carmarthenshire.gov.wales/media/yozlrfbc/order-english-2025.pdf#page=65) |

Great Orme follows Marine Drive around the headland, from 401.86 m to 3,771.97 m along the road from the North Shore tollbooth (OSM node 36150316). The contemporary stage guide identifies the direction and the start near the tollbooth. The published full stage measured 4.74 km. The Ceredigion sections were identified by matching road junctions, turns and the direction markers against the red competition route on the published maps. Their coordinates come from the corresponding mapped roads. The organiser's map artwork is available from the source links.

## Verified course features

Distances are measured from the first TSV row in the direction shown on the stage map. These observations support locally authored navigation calls.

| Section | Metres | Mapped feature |
| --- | ---: | --- |
| Great Orme | 1,365.38 | Follow Marine Drive past the inland road joining from the left at [node 5064705259](https://www.openstreetmap.org/node/5064705259). |
| Mydroilyn | 1,143.08 | Turn left off the B4342 in Mydroilyn at [node 567575353](https://www.openstreetmap.org/node/567575353). |
| Mydroilyn | 3,046.39 | Continue past a lane on the right at [node 1664665053](https://www.openstreetmap.org/node/1664665053). |
| Mydroilyn | 4,162.20 | Bear right past the left branch at [node 774003924](https://www.openstreetmap.org/node/774003924). |
| Nant y Moch | 1,476.76 | Pass the junction on the right at [node 1191272350](https://www.openstreetmap.org/node/1191272350). |
| Nant y Moch | 2,297.13–2,631.33 | Cross the reservoir dam, whose [mapped crest](https://www.openstreetmap.org/way/805414842) follows the road for 334 m. |
| Y Diafol | 1,973.36 | Keep right at [node 264492391](https://www.openstreetmap.org/node/264492391) where a minor road forks left. |
| Y Diafol | 3,203.53–3,220.84 | Cross the 17 m [mapped bridge](https://www.openstreetmap.org/way/894176182). |

The adjoining lanes at seven junctions are bundled in [road-branches.json](road-branches.json). Coordinates follow each real branch from its junction in longitude, latitude order. The B4342 branch uses 84 m across two OSM ways. The other six branches extend 140 m. A surface value of `unspecified` means the OSM road classification was present and its surface tag was absent.

## Road and elevation data

Road geometry © OpenStreetMap contributors, made available under the [Open Database License 1.0](../ODbL-1.0.txt). Coordinate derivatives in these files carry the same licence. [OpenStreetMap attribution and terms](https://www.openstreetmap.org/copyright).

Each row records the incoming OSM way ID, node ID, WGS84 latitude and longitude in degrees, cumulative horizontal distance in metres from the first row, and interpolated road-corridor elevation in metres. Sequence and direction are explicit. Source way revisions below give the original order of the road segments, with each entry in way/version format. OSM preserves earlier revisions. For example, the first Great Orme way revision lists its ordered nodes at [OSM API way 113723651 version 27](https://api.openstreetmap.org/api/0.6/way/113723651/27).

| Section | Way revisions in race direction |
| --- | --- |
| Great Orme | 113723651/27, 316659000/15, 5184279/34 |
| Y Diafol | 133906690/4, 133906694/6, 133906670/5, 133906675/9, 894176182/3, 894176181/4, 24376401/10 |
| Mydroilyn | 979504352/4, 979504356/1, 153837614/5, 847794458/4, 124255217/7, 62088454/9 |
| Nant y Moch | 521554073/12, 521554075/4, 1246881042/2, 519646881/11, 519646882/4, 103182789/42 |

To reproduce the centreline, follow the listed ways from the first node to the last. Retain every intervening node once, sharing the junction at each change of way. Distances use 111,196 m per degree of latitude and the same factor multiplied by the cosine of latitude for longitude.

Terrain heights come from NASA's Shuttle Radar Topography Mission, retrieved through Open Topo Data's public SRTM30m endpoint. Queries used the first road node, the next node at least 90 m farther along the road from the last sample, and the final node. Values between samples use linear interpolation against cumulative road distance. Great Orme and Y Diafol were sampled along a longer stretch before selecting their interior sections. The 30 m DEM represents terrain around the road. Its cliff, tree and bridge elevations can differ from the road deck. [SRTM dataset and vertical datum](https://www.opentopodata.org/datasets/srtm/).

The seven mapped side roads in `road-branches.json` meet their competition roads at the original OSM junction nodes. The Mydroilyn and Y Diafol bridge ways carry parapets. The 334 m Nant y Moch dam crossing has a level carriageway between nodes 9751665229 and 9751665239. Its height comes from the game’s cut-and-fill fit to the approaches and sits roughly 2.2 m above the modelled reservoir. [Mapped Nant y Moch dam](https://www.openstreetmap.org/way/805414842)

## Tree cover and standing water

The venue scenery uses the ESA WorldCover 2021 v200 land-cover map. Class 10 supplies the woodland mask and class 80 supplies the Great Orme coastline and the Nant y Moch reservoir shoreline. The importer samples the source at 16 m intervals, omits water bodies smaller than 3,600 m² and simplifies larger shorelines with a 12 m tolerance. The game samples tree cover on its existing 32 m vegetation grid. Standing water depth increases to 2.4 m over the first 16 m offshore. This depth is a gameplay approximation. [ESA WorldCover dataset and attribution](https://esa-worldcover.org/en/data-access)

© ESA WorldCover project 2021 / Contains modified Copernicus Sentinel data (2021) processed by ESA WorldCover consortium. The bundled `*.cover.json.gz` files and the derived venue tree masks and shore geometry use the Creative Commons Attribution 4.0 licence. [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) · [ESA WorldCover 2021 v200](https://doi.org/10.5281/zenodo.7254221)

The default build reads the bundled crops offline. To repeat the optional upstream import, install Rasterio and Shapely 2.1 or later and run `python3 tools/region/race_landcover.py PATH_TO_TIF`. The WGS84 source tile SHA-256 is `7d4c7c9e143b289a48e1c91a058566b787407521014ab4e2b7a43099cadf780e`. [N51W006 source GeoTIFF](https://esa-worldcover.s3.eu-central-1.amazonaws.com/v200/2021/map/ESA_WorldCover_10m_2021_v200_N51W006_Map.tif)
