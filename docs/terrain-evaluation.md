# Welsh region terrain evaluation

Desktop and Quest draw the distant Welsh landscape from an offline right-triangulated irregular network (RTIN). Both use the native road-aware ground for tyres, water and the detailed driving area. The distant bake covers 2,340 tiles and has a verified maximum vertical difference of 1.999 m wherever it simplifies the native surface.

## Production distant landscape

The renderer keeps the 5 × 5 driving window and a surrounding two-tile ring. The ring holds up to **56 ground meshes**. When the car crosses a tile, overlapping GPU meshes stay resident. The archive stores **411,187 triangles**, compared with **2,133,372** in the equivalent native ground sheets. It occupies **4,514,566 bytes**. Of 2,340 tiles, 2,332 use RTIN geometry and eight store native triangles. Four of the exact tiles surround the Foundry and preserve the original district's cutout. The asset stores local 4 m lattice coordinates, float heights, compact normals and indexed triangles. It works offline on both platforms. [Shipped terrain archive](../assets/terrain/dyfi.rtin) · [XR64 renderer](../src/world_renderer.cpp)

The baker starts with Mapbox MARTINI's shared-midpoint split rule. A split propagates up the triangle hierarchy on both sides of a shared edge. At the finest level the baker can expose both halves of a 4 m square and select its diagonal against the native centre height. It checks every candidate triangle against every overlapping native plane. The difference between two planes is linear, so its vertical extrema lie at vertices of their intersection polygon, including where their edges intersect between samples. A failed bound triggers another split or a return to the native triangles. The worst measured RTIN difference was **1.99892 m**. The tile border is checked against every 4 m native edge sample with a **0.95 mm** tolerance. Rendered roads and materials continue to follow the detailed ground inside the driving window. [Baker and geometric certificate](../tools/terrain-evaluation/bake.cpp) · [Mapbox MARTINI](https://github.com/mapbox/martini) · [ISC notice](../assets/licenses/MARTINI-ISC.txt)

An independent full-map check sampled 9,568,764 off-grid positions on the rendered archive. Its worst sampled height difference was 1.9161 m, and its independent continuous check also measured 1.99892 m. On 586,888 seam samples the worst discrepancy against native terrain or the neighboring near placeholder was 0.916 mm. Neighboring baked tiles differed by at most 0.756 mm. [Independent archive and streaming checks](../tests/distant_landscape.cpp)

The renderer checks the source fingerprint, archive directory, individual tile checksums, finite heights, vertex indices, normals, winding and projected area. If one record is damaged, its tile uses the native ground triangles. A missing file, outdated source fingerprint or invalid directory applies the same fallback throughout the ring. This path preserves the ground shape and Foundry cutout. It uses flat face normals. [Asset reader and bounded fallback](../src/distant_terrain.cpp) · [Source fingerprint inputs](../cmake/terrain_fingerprint.cmake)

| Maximum across the map | Expanded triangles in the distant ring | Vertex and normal buffer payload |
|---|---:|---:|
| Healthy archive | 30,433 | 4.53 MiB |
| One damaged tile in the ring | 35,474 | 5.28 MiB |
| Entire archive unavailable | 152,626 | 22.71 MiB |

These figures cover the outer ground only at 52 bytes per expanded vertex. The largest baked tile contains 2,163 triangles. The largest native replacement, tile (10, −5), contains 6,314 triangles (0.94 MiB) and took 6.0 ms median over 15 constructions. Two desktop CPU runs measured **14.5–29.7 ms** to open and verify the whole archive. Across all tiles, median construction took 0.004 ms with the bake and 0.046–0.057 ms on the native fallback. The corresponding 95th percentiles were 0.028–0.030 ms and 2.63–5.54 ms. Constructing the most triangle-dense healthy ring from scratch took **0.92–0.95 ms**. With the entire archive missing, the most expensive ring by triangle count took **101–208 ms**. Each ring figure is the median of seven runs with warmed terrain data. These are CPU measurements on the development machine during varying build activity. They exclude GPU uploads and headset performance.

To rebuild, configure desktop CMake in Release mode with the normal project prerequisites. The optional target creates the archive and source stamp together. A change to a fingerprinted terrain source requires a fresh bake. The second build recompiles the reader with the generated stamp.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target forza_bake_terrain
build/forza_bake_terrain assets/terrain/dyfi.rtin src/distant_terrain_stamp.inc
cmake --build build --target forzageddon forza_test_streaming
ctest --test-dir build -R '^forza_streaming$' --output-on-failure
build/forza_test_streaming assets/terrain/dyfi.rtin --landscape-audit
```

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

Before the RTIN bake, the CPU-only streaming benchmark constructed the complete 25-placeholder window and its distant ring in **4.3–9.5 ms** across three representative positions on the development machine, averaging 15 repetitions per position with terrain data initialized. These meshes contained 5,110–9,572 triangles per full window. On a normal one-tile crossing, 20 of the 25 tiles stay resident. These timings do not include GPU uploads, headset rendering or cold application startup.

## Extending elevation coverage

The old 195 × 152 crop omitted the eastern and western ends of the expanded map. Bilinear sampling clamped 13,050 of 37,845 output nodes to its boundary. Of these, 6,098 also fell outside the four transplanted stage rasters. On some hillsides the same elevation repeated for kilometres. The new 298 × 102 crop starts at column 35 and row 370 of the same checksum-verified NASA/USGS SRTM3 tile. It supplies four source neighbors for **all 37,845 output nodes**, adding 1,187 compressed bytes. The generator now rejects an undersized source. The four measured stage patches still blend into Dyfi at their authored locations. [Source elevation, attribution and rebuild](../data/region/README.md) · [USGS SRTM archive](https://www.usgs.gov/centers/eros/science/usgs-eros-archive-digital-elevation-shuttle-radar-topography-mission-srtm)

Relative to revision `90d0616`, 7,910 output heights changed. Among those changed points, the absolute difference has a median of 74.25 m, a 95th percentile of 328.25 m and a maximum of 490.5 m. The western flank at z = −4,032 m now rises 145 m between x = −5,056 and −4,608 m. An eastern transect at z = 1,920 m rises 132.25 m between x = 10,496 and 11,136 m. Both previously had zero relief. Tests exercise these transects through the game's contact surface.

All generated route, road, building, landcover and water tables outside the DEM are byte-identical to the previous revision. Across 14,798 probes along the sixteen regional event paths, sampled every 4 m from each polyline vertex, the maximum change in driven height was **10.4 mm**, on the Mydroilyn section. Five probes changed by more than 1 mm. Across 57,000 road-centre probes the 95th percentile absolute grade stayed at 14.11% and the steepest sampled grade stayed at 20.27%. The full revised-map audit covered 5,774,941 triangles and 137,228 road-centre probes. It found zero surface, tyre, water, triangle coverage or edge failures. The largest measured ground/contact error was 0.794 mm, and the largest edge error was 0.826 mm.

**GDAL 3.12.2.** An independent GDAL bilinear sampler read the bundled signed-16 SRTM crop at pixel-centred coordinates. After applying the game's four venue transforms and blend weights, the largest difference from the compiled DEM was 0.125 m, the expected rounding bound for quarter-metre storage. The test reuses the game's venue placement, so geographic placement accuracy needs other evidence. Across the new full footprint, cubic and bilinear interpolation differed by 2.88 m at the 95th percentile and by up to 8.41 m. Denser mesh sampling cannot recover measurements absent from the source terrain. [GDAL raster interpolation API](https://gdal.org/en/stable/api/raster_c_api.html)

## Constraining MARTINI terrain meshes

Mapbox MARTINI 0.2.0 generated right-triangulated irregular networks from forty 65 × 65 grids on the new terrain. The sample covers 2 × 2 neighborhoods at the seven rally starts, Nant y Moch, Aberllefenni and the Foundry exit. Independent tile simplification left gaps, and one finest-level triangle crossed the actual Great Orme cliff crease near (−830.5, 654.5). At zero tolerance the unmodified candidate preserved all supplied 4 m source nodes within one micrometre but differed by 9.69 m inside a cell. [Mapbox MARTINI source](https://github.com/mapbox/martini)

The adapted candidate pins every boundary node to the actual edge and propagates the required splits through MARTINI's midpoint hierarchy. An independent native sample at each 4 m square centre guides the diagonal choice of fully refined squares. If a candidate misses a node or centre beyond the requested threshold, another pass refines its neighborhood. The two evaluation sweeps use **different locations from any refinement inputs**. They sample 163,840 points each, at offsets (1.5, 2.5) m and (3.25, 0.75) m. The seam test checks both sides of forty shared tile boundaries. The full uniform reference grid would use 327,680 triangles. All these counts describe height geometry alone. [Offline adaptation](../tools/terrain-evaluation/martini-conditioned.cjs)

| Requested tolerance | Stock / adapted triangles | Stock / adapted p95, first sweep | Stock / adapted worst, both sweeps | Stock / adapted worst tile seam |
|---:|---:|---:|---:|---:|
| 0 m | 122,118 / 148,188 | 0.019 / <0.001 m | 9.690 / 0.150 m | <0.001 / 0 m |
| 0.25 m | 32,575 / 66,278 | 0.112 / 0.074 m | 9.690 / 0.272 m | 0.250 / 0 m |
| 1 m | 13,341 / 48,550 | 0.558 / 0.316 m | 9.690 / 1.000 m | 1.188 / 0 m |
| 4 m | 3,406 / 40,036 | 2.379 / 0.906 m | 9.690 / 3.786 m | 4.000 / 0 m |

Pinning borders raises the triangle count significantly at high tolerances. The tightest adapted case still missed a subcell point near the Foundry approach by 0.150 m. That trial exposed why independent subcell samples and coupled edge splits matter. The production baker above adds a continuous geometric certificate and a native fallback. The JavaScript trial was measured offline.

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
"$b/probe" --route-profiles > "$b/route-profiles.tsv"
python3 tools/terrain-evaluation/dem.py
npm install --prefix "$b/candidates" --ignore-scripts --no-audit --no-fund @mapbox/martini@0.2.0
NODE_PATH="$b/candidates/node_modules" node tools/terrain-evaluation/martini.cjs "$b/tiles.jsonl"
NODE_PATH="$b/candidates/node_modules" node tools/terrain-evaluation/martini.cjs "$b/tiles.jsonl" --conditioned
```
