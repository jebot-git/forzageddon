# Welsh region terrain evaluation

Keep the road-aware terrain mesh for driving. It can represent the camber, verges, dry crossings and separate water depth that a rally car needs. Two repairs bring the detailed ground and the temporary streaming meshes into agreement at Great Orme. GDAL adds a useful independent check to the offline height import. A trial of Mapbox MARTINI produced much smaller meshes, with errors too large for vehicle contact on this coast.

## Where the terrain separated

The region occupies 2,340 tiles of 256 × 256 m. The existing base grid refines from 32 to 8 and 4 m near roads and watercourses. At Great Orme a separate 16 m coastal mask pulls heights toward sea level. Adjacent cells previously could choose different subdivisions through the same transition. A second problem affected the temporary terrain used until a tile loads. It connected widely spaced heights with straight edges even where the loaded terrain followed a cliff or graded road. These defects need separate measurements.

| Test in world metres | Before | After |
|---|---:|---:|
| Detailed triangle edges against the contact surface, all regional tiles plus Foundry | 411 failures, worst 60.553 m at (−816, 640) | 0 failures, worst 0.000826 m |
| Detailed triangle centres against contact, same full audit | Worst 0.000809 m | Worst 0.000809 m |
| Former 32 m placeholder boundary against contact, 548,352 samples | 43,883 above 0.035 m, worst 49.615 m at (−1280, 979) | Replaced |
| Generated replacement placeholder perimeter, all regional tiles, 1,197,072 samples | — | Worst 0.000885 m |
| Generated distant ring where it touches resident terrain, every eighth origin, 681,608 samples | — | Worst 0.000885 m |

Cells now refine wherever the coastal mask changes between land and sea. An isolated comparison with only this change added 34,783 ground triangles across the whole region, or 0.61%. Horizontal triangle area remained within 0.028 m² of its target in every 65,536 m² tile, accounting for the Foundry cutout. The placeholder and distant ring now trace the same 4 m boundary samples as the detailed ground. Straight spans discard redundant vertices. Coarse interiors still use the overview relief. Sampling the boundary does not build the detailed tile.

The CPU-only streaming benchmark constructed the complete 25-placeholder window and its distant ring in **4.3–9.5 ms** across three representative positions on the development machine, averaging 15 repetitions per position with terrain data initialized. These meshes contained 5,110–9,572 triangles per full window. On a normal one-tile crossing, 20 of the 25 tiles stay resident. These timings do not include GPU uploads, headset rendering or cold application startup.

## Offline tool trials

**GDAL 3.12.2.** The independent GDAL raster sampler read the bundled 195 × 152 signed-16 SRTM crop at pixel-centred coordinates. After applying the project's four existing venue transforms and blend weights, the maximum difference from the compiled DEM at **all 37,845 output nodes was 0.125 m**, exactly the expected rounding bound for quarter-metre storage. The test reuses the game's venue placement, so it checks elevation resampling and quantization, not georeferencing. Inside the base crop, cubic and bilinear interpolation differed by 2.91 m at the 95th percentile and by up to 8.41 m across 24,795 nodes. Changing interpolators alone cannot establish which surface is closer to the real ground. [GDAL raster interpolation API](https://gdal.org/en/stable/api/raster_c_api.html) · [Regional source files and placement](../data/region/README.md)

**Source coverage.** 13,050 output nodes extend beyond the base SRTM crop and clamp to its edge. Four transplanted stage rasters cover some of that area, but **6,098 nodes (16.1%) fall outside all five footprints**. Treat these heights as authored connective terrain. For greater geographical fidelity, expand the source crop and review transitions before raising mesh density. The original measurements, transformed venues and authored links have different meanings. [Source elevation and data provenance](../data/region/README.md) · [USGS SRTM archive](https://www.usgs.gov/centers/eros/science/usgs-eros-archive-digital-elevation-shuttle-radar-topography-mission-srtm)

**Mapbox MARTINI 0.2.0.** The upstream ISC-licensed implementation generated right-triangulated irregular networks from forty 65 × 65 tile grids. The sample covers 2 × 2 neighborhoods at the seven rally starts, Nant y Moch, Aberllefenni and the Foundry exit. Each candidate mesh was rasterized and compared against the actual game surface at 163,840 subcell points, offset 1.5 m and 2.5 m in the two axes. The seam test checks both independently tessellated sides of forty shared boundaries. A uniform 4 m grid on these forty tiles would use 327,680 triangles. All counts in this comparison exclude roads as separate material regions, props and water geometry. [Mapbox MARTINI source](https://github.com/mapbox/martini)

| Requested tolerance | Triangles | Subcell error, p95 | Subcell error, max | Gap at neighboring tile edges, max |
|---:|---:|---:|---:|---:|
| 0 m | 122,120 | 0.019 m | 9.690 m | <0.001 m |
| 0.25 m | 32,577 | 0.112 m | 9.690 m | 0.250 m |
| 1 m | 13,340 | 0.559 m | 9.690 m | 1.188 m |
| 4 m | 3,397 | 2.379 m | 9.690 m | 4.000 m |

The largest subcell discrepancy occurred at (−830.5, 654.5) on Great Orme. At zero tolerance, the candidate preserved every supplied grid node to within 0.000001 m while still cutting across the game's within-cell profile. A far-terrain experiment could use this simplifier with prescribed shared edges. A vehicle-contact replacement would also need to preserve the original triangle planes, road and water boundaries and independently test subcell contact.

**Other open-source approaches.** GRASS GIS `r.hydrodem` can remove artificial depressions in a source DEM. Its role here would be offline catchment authoring followed by a comparison against mapped water. Global depression filling could remove deliberate hollows around quarries and reservoirs. Terrain3D supplies terrain LOD, collision and editing for Godot 4. Adopting its runtime would entail integrating Godot terrain, rendering and physics into the XR64 application and reauthoring graded roads and water interfaces. Neither tool was benchmarked in this trial. [GRASS `r.hydrodem`](https://grass.osgeo.org/grass-stable/manuals/addons/r.hydrodem.html) · [Terrain3D](https://github.com/TokisanGames/Terrain3D) · [Terrain3D collision guidance](https://terrain3d.readthedocs.io/en/stable/docs/tips.html)

## Reproduce the measurements

Run from the repository root with its desktop build prerequisites, Python 3, GDAL 3.10+ and Node.js. The tests use static libraries and CPU mesh generation and do not open the game. The npm step installs the pinned candidate outside the repository. The native before/after geometry comparison used revision `0df0b88` followed by the coastal refinement. The broader map audit also covers the Foundry and the shared grip and water fixes.

```sh
b=/tmp/forzageddon-terrain-evaluation
cmake -S . -B "$b" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$b" --target forza_game
for test in probe fallback; do
  c++ -std=c++20 -O2 -Isrc -Iengine/include "tools/terrain-evaluation/$test.cpp" \
    "$b/libforza_game.a" "$b/engine/libxrengine.a" -o "$b/$test"
done
"$b/probe" "$b/tiles.jsonl"
"$b/fallback"
python3 tools/terrain-evaluation/dem.py
npm install --prefix "$b/candidates" --ignore-scripts --no-audit --no-fund @mapbox/martini@0.2.0
NODE_PATH="$b/candidates/node_modules" node tools/terrain-evaluation/martini.cjs "$b/tiles.jsonl"
```
