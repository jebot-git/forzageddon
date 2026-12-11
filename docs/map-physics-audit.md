# Map collision and surface physics audit

The baseline was Forzageddon `0df0b88` with XR64 `7ee10a7`. The tests use the baked Welsh region, Foundry geometry and production physics code. All driving runs were headless. For comparison with other engines, see the [TORCS handling evaluation](torcs-evaluation.md) and [terrain generation evaluation](terrain-evaluation.md).

## Map results

| Check | Baseline | After repair |
|---|---:|---:|
| Detailed ground edges outside 35 mm of physics height | 411, worst 60.553 m | 0, worst 0.000826 m |
| Rendered ground finishes disagreeing with tire surface | 264,383 sampled triangles | 0 |
| Visible water samples reporting zero depth | 4,411 | 0 |
| Dry ground samples reporting positive water depth | 0 | 0 |

The full scan built all 2,340 regional chunks and the Foundry ground. Of the 5,774,941 triangles after repair, 280,678 were too thin for an unambiguous float-coordinate centroid classification. They still contributed to area coverage. The other triangles supplied 5,238,289 dry points and 255,974 water points. The checks compare triangle centres and edge midpoints against the height samplers, with an explicit bed-depth allowance under water. All vertices were finite, no triangle had reversed winding, and maximum area error per tile was 0.028 m². Counts represent samples, not square metres.

* **Foundry.** The renderer painted concrete yards, joints, asphalt, gravel shoulders and markings in layers. The tire sampler only measured distance from road centrelines. It now queries the same polygons and layer order through a spatial index. A moving car crossing the road edge into a concrete yard exercises each front and rear tire independently.
* **Rivers.** Shingle used grass traction. At bends, the visible banks followed the ribbon mesh while the bed depth came from rounded centreline segments. Depth and river shading now use the same bank cross section. Roads and bridge decks keep precedence where surfaces overlap.
* **Coast and streaming.** Great Orme's sea mask changed heights inside cells that could be drawn at different resolutions. Coastal transitions now receive detail on both sides. Temporary stream tiles and the distant terrain ring sample their shared boundary against the detailed height field. [Perimeter measurements](terrain-evaluation.md)
* **Oblique collisions.** A stock car at 45° registered a wall crash clearing a narrow post by 0.565 m. Player and wreck collisions now sweep the oriented footprint against the static obstacle. The tests include both near misses and actual strikes.

The audit sampled the 828 regional road polylines at intervals of at most 2 m. All 137,228 centreline points over 267.25 km had road grip, were dry and lay outside the indexed static blockers. The centreline test measures point clearance. Moving-car trials separately check vehicle-width clearance on selected routes.

## Driving results

The braking matrix crossed 16 cars, three stage setups, three tire options, three axle differentials, three mapped surfaces and dry, saturated and snow-covered conditions. All 3,888 runs stopped within ten seconds. An early run exposed the Vector PX engaging automatic reverse during a sideways slide on saturated grass. Direction changes now wait until total horizontal speed reaches 0.25 m/s or less. Wet and snow-covered stops each took more distance than dry stops on the same strip and setup. The distances below are for the stock Cinder R4, from 70 km/h to below 0.5 m/s. Each surface uses its own mapped straight, so these numbers include its local grade.

| Surface | Dry | Saturated | Snow-covered |
|---|---:|---:|---:|
| Asphalt | 15.53 m | 20.92 m | 35.06 m |
| Gravel | 23.65 m | 27.33 m | 34.08 m |
| Grass | 30.11 m | 42.83 m | 43.10 m |

The collision audit ran 208 short trajectories across 15 regional routes with 30 Hz and 120 Hz inputs. The driving solver substeps to 120 Hz. Of these samples, 111 started on a grade or bank. The audit also ran nine powered ramp launches, 32 hillside drops up to 138.7 m, 60 high-speed obstacle strikes and passes, six bidirectional bridge/dam traversals, and three deep-water entries and recoveries. Five longer drives using steering and pedals completed 105 gates without a crash.

## Rooftops, parapets and ramp faces

Foundry workshops support the car on their flat tar roofs. Village houses use the two inclined slate faces visible in the mesh. The bridge barriers follow short sections of the stone or timber parapet. Collision uses the car’s height and orientation when its footprint reaches a wall. Around these structures and the three launch ramps, side contacts run on the same 120 Hz clock as the suspension, including for a caller using a 250 ms frame.

The audit compared 96 rendered slate triangles on 24 village buildings and the two flat roof triangles on a Foundry workshop with their physical surfaces. It exercised vertical arrivals at 5, 40 and 85 m/s downward, a descending entry across an eave, driving off the workshop onto the street, and exits from both faces of a pitched roof. In the 40 m/s drop, the workshop’s top was at Y = 8.08 m and the chassis origin reached 7.93 m under suspension compression. The village ridge was at 15.31 m and the central skid plate supported the chassis origin at 15.12 m. A car dropped centrally onto the ridge can high-center with the tires unloaded.

The same suite drove into and flew over both sides of a paved bridge and a gravel bridge, dropped the chassis directly onto each narrow parapet, and tested the side and back of all three ramps at four caller frame rates. Each bridge also supports driving along the deck in both directions. The original probes that struck an invisible side 12 m above a cottage and 7 m above a bridge rail now clear both structures. An independent frame-rate sweep covered 540 descending workshop entries, 3,780 grazing approaches and 90 ramp ground strikes and overflights at 120, 30, 15, 8 and 4 Hz. In 45 pavement passes beside the workshop, adding roof collision produced zero measured horizontal or vertical displacement relative to the control.

Roof support extends to the wall footprint. Roof overhangs of up to 23 cm, individual chimneys, vents and raised skylights are visual details. Rail sections approximate a sloping cap in roughly one-metre intervals and omit the extra 7 cm of post height. The car uses four wheel probes and a central skid plate, so a body corner alone cannot balance on the edge of a narrow cap. Bridge decks use a road heightfield and have no drivable underside.

Tree trunks, tent and sign supports, isolated bank rocks and the industrial tank and conveyor supports retain horizontal blockers. Patrol vehicles, loose wrecks and roadside props follow the terrain horizontally. Player contacts use the actors’ elevation. Loose wrecks also compare vertical extents at the time their paths meet. The collision audit drives wrecks past cars and crates on adjacent ledges 5 m apart and into the same targets on flat and banked roads. Loose actors follow the ground and check its height against finite walls. Pedestrian sight lines and blast occlusion also use horizontal footprints.

## Reproduce

From a release build with testing enabled, run the ordinary suite and the extended sweeps below. The map audit defaults to a representative chunk selection in CTest. The full mode visits every chunk. The optional experiments for external engines have their own instructions in the linked evaluations.

```sh
ctest --test-dir build --output-on-failure
./build/forza_test_map_surface_audit --all-chunks
./build/forza_test_surface_physics --matrix
./build/forza_test_collision_audit
./build/forza_test_collision_audit --heights
```

The audit ran on desktop CPU. The four collision, surface and streaming suites also passed with undefined-behavior sanitization. These checks cover consistency and simulation behavior. They do not measure Quest frame time, wheel force-feedback feel, or fidelity to real vehicle telemetry.
