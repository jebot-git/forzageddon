# Vehicle and character models

All 16 chassis ship as editable MD3 animations. The lineup includes a station wagon, a step van, an open four-wheel drive and two pickups with recessed beds. Each has a separate silhouette and four independently crushable body regions. The in-game garage controls paint, cosmetic kits, tires, springs and stage equipment. The model captures below use the XR64 renderer in Switchback Foundry.

![The 16 chassis in garage order, shown with their standard tires and Club kit](vehicle-roster.png)

## Body sources

| Chassis | Body geometry |
| --- | --- |
| Cinder R4 | Alexander123’s Street Racing Car FBX, CarBody mesh, with fitted glass, recessed lights, trim and competition hardware |
| Vela S2 | Rohezal’s Corradon OBJ, Line02 body mesh, with fitted glass, lamp clusters and a rear aerofoil |
| Larch Estate, Meridian 1600, Pika Sprint, Kestrel Tourer | GGBotNet’s PSX Cars 1–4, respectively a station wagon, saloon, three-door hatch and minivan |
| Union Interceptor, Brass Eight, Parcel Express | GGBotNet’s Car 5 police body including the lightbar, Car 7 vintage tourer and Car 8 step van |
| Nomad 452 | Mehozavr’s UAZ 452 FBX and the two original paint atlases |
| Tundra Scout | artie31’s Soviet off-road FBX, with the hardtop cut back to the windshield and new open cabin, seats and roll bar. The donor rear-mounted spare is retained |
| Solstice GT | Alexander123’s free coupe Unity package, using the FBX body and metal bumper. The game fits its own selectable rear aerofoil |
| Breakwater Ute | Original Forma single cab with separate bed sides, ribbed floor, tailgate and bumper |
| Switchback RS | Cinder donor widened and lowered, with individual fender flares, dive planes, front splitter, roof duct and selectable high-mounted hillclimb wing |
| Outrider Baja | Original raised Forma pickup with open bed, spare wheel, braced cage, side bars and five roof lamps |
| Vector PX | Original Forma closed prototype with pontoon fenders, cockpit bubble, dorsal fin, louvers, floor and wing |

The six imported vehicle collections above are marked CC0 by their authors. Original donor wheels are replaced by the game's steering and spinning units. The PSX atlas and UAZ liveries are converted by clipping the actual donor UV triangles along color-region boundaries. This retains the shapes of the windows, doors, grilles and lights in XR64’s Gouraud renderer. The reference list also links to eubz’s RedCar, which was inspected during donor selection. [Supplied reference list](https://pastebin.com/htysSZ8T) · [Street Racing Car](https://opengameart.org/content/street-racing-car) · [Car VW Corradon](https://opengameart.org/content/car-vw-corradon) · [PSX Style Cars](https://opengameart.org/content/psx-style-cars) · [UAZ 452](https://opengameart.org/content/uaz-452-utility-van-lowpoly) · [Soviet off-road vehicle](https://opengameart.org/content/soviet-military-off-road-vehicle) · [Free coupe](https://opengameart.org/content/3d-car-low-poly-free) · [RedCar](https://opengameart.org/content/redcar).

## Sources studied

The three optimized OpenRally GLBs were opened in Blender in the same three-quarter view. The Bantam Turbo has a blocky cabin, contrasting roof panel, short nose, round auxiliary lamps and short rear overhang. Its normalized width and height are about 0.485 and 0.343 of body length. Those proportions informed the selection of a compact hatch donor and the raid lamp rack. The Phantom B is noticeably lower at 0.261 of body length and has upright endplates on a tall, full-width rear wing. These features informed the Vela’s removable aerofoil and endplates. The Kodiak Raid has deeply contrasting hood graphics and broad dark sill and arch trim, which informed the painted flashes and dark lower edges. Each reference GLB contains a body mesh with wheel openings. The Forzageddon body donors and kit geometry are listed below. [Bantam Turbo GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_bantam_turbo_opt.glb) · [Phantom B GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_phantom_b_opt.glb) · [Kodiak Raid GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_kodiak_raid_opt.glb).

Q3Rally’s Mini MD3 separates the glass, roof, main body, bumpers and lights. Its wheel has 46 rim triangles and 24 tread triangles, and the body identifies four wheel mounting points. Forzageddon uses separate rim and tread surfaces, independently shaded glass and lamps, flat-color race markings and four rotating hubs. The archived QuakeRally five-spoke wheel also informed the open-spoke tarmac wheel design. [Q3Rally Mini body](https://github.com/Q3Rally-Team/q3rally/blob/f6f4e5d3d27d13718af9885b516fc95174cb6a20/baseq3r/models/players/mini/body.md3) · [Q3Rally Mini wheel](https://github.com/Q3Rally-Team/q3rally/blob/f6f4e5d3d27d13718af9885b516fc95174cb6a20/baseq3r/models/players/mini/wheel.md3) · [QuakeRally vehicle and wheel archive](https://www.q3rally.com/quakerally/).

## Equipment and damage

The five wheel faces are pressed steel, vintage bronze, rally spokes, split spokes and directional fan blades. Street tires use a low-profile sidewall. Gravel uses a smaller rim, block tread, mudflaps and 52 mm of chassis lift. Raid uses deeper tread, a tucked-in sump shield and 135 mm of lift. Four forward lamps bolt to the grille on most Raid cars. The Outrider keeps its existing five-lamp roof bar.

Club, Sport and Works fit different hardware to each body family. Competition cars carry one blade with progressively taller stays and endplates. The Solstice, Switchback and Vector have a single set of rear-wing mounts. The estate and vans use roof pads and rails. The two pickups carry equipment along their cargo-bed sides. The Scout uses its roll bar and rear sill as rack mounts. The Brass Eight keeps the external fenders and adds brightwork to its running boards. The geometry is sampled at every attachment point, including the feet under each wing, the lamp brackets and the underside mounts for the sump shield.

The vertex-color bake gives the original donors and Forma bodies a common range for paint, reflective glass, optics and rubber. Small tail lamps and indicators retain their source colors through atlas reduction. On the Cinder and Vela, window seals and race markings follow the original panel triangles around folds and shut lines. The wheel openings include recessed liners and clearance for the steered tire at the lowest spring setting.

![Rear three-quarter view of all 16 cars with the Works kit and Raid equipment](vehicle-fitment.png)

![Both starter chassis fitted for Tarmac, Gravel and Raid, with Club, Sport and Works equipment](rally-setups.png)

Each exterior uses 13 MD3 frames with constant vertex order. Frame 0 is intact. Frames 1–3 compress the front, 4–6 the rear, 7–9 the left and 10–12 the right. XR64 combines these displacements independently on the shell, glass, lights and accessories. The front wheels also steer, and each tire spins around its own axle.

The chase model drives each hub from its own suspension travel. The hub drops when its tire loses support and rises on compression up to the available clearance inside the fitted wheel arch. The Tarmac, Gravel and Raid models have tread radii of 0.377, 0.401 and 0.448 m. Previously, a rim speed of 20 m/s produced 9.50 visual revolutions per second for all three. It now produces 8.44, 7.94 and 7.11 respectively, including when a tire swap changes the stage’s usual wheel. The gearbox and tire-force calibration still use their original effective rolling radius.

All sixteen exterior models are authored around axles at ±1.30 m and hubs at ±0.895 m. Giving the physics sixteen distinct wheelbases would also require moving those pivots and recutting the arches. Player contacts with civilian traffic use a convex outline and roof height measured from each stock Tarmac/Club MD3. These outlines retain offset bumpers and asymmetric bodywork. Map walls still use the common player chassis footprint. The 16 stock exterior lengths range from 3.59 m for the Brass Eight to 4.84 m for the Nomad. Regenerate the contact profiles after changing player body meshes with `python3 tools/models/player_footprints.py`. Speed-dependent downforce on the winged cars is another candidate for a handling pass. The existing comparison identifies high-speed turns, terminal speed and jump distance as the measurements needed to tune it. [Chassis measurements](chassis-comparison.md#downforce-at-racing-speeds)

## Cockpit fit

Each car has measured stations for the seat, cowl, windshield header and roof. The dash meets the actual bonnet mesh, the mirror stems attach to the screen or doors, and the windshield effects use that same glass plane. The Nomad places the driver above the front axle, the Tundra leaves the space above its windshield open, and the Vector has a central driving position. The digital fit checks measured at most 3.1 cm between the cowl and the exterior bonnet near the centerline across the roster.

Vintage, utility, touring, rally and prototype interiors differ in rim shape, trim and fascia. The desktop seated view includes the steering wheel and the road in the same frame. OpenXR uses the physical seat origin and tracked head pose. [Cabin geometry and optics tests](../tests/cockpit.cpp)

![Breakwater Ute in Raid setup with progressive front and left-panel damage](raid-damage.png)

## Rebuilding the models

The normalized CC0 donor geometry, vertex colors and source-refresh scripts live in `tools/models/`. The checked-in Forma-Pipe profiles and `coachwork.py` define the hardware and original bodies. The baker starts the pinned `forma-3d@0.4.6` MCP server over stdio JSON-RPC, calls its scene evaluator and imports its temporary GLB with node transforms intact. Stock runtime builds load the checked-in MD3 files. [Forma 0.4.6 package](https://www.npmjs.com/package/forma-3d/v/0.4.6).

```sh
python3 tools/generate_models.py
```

The baker requires Python 3 and Node.js/npm. Pass `--forma-mcp PATH` for an existing Forma 0.4.6 installation. Pass `--cars larch outrider` to rebuild individual chassis. To refresh the normalized snapshots from the original archives, install Pillow and Blender, then run these commands first. Both scripts check each archive's SHA-256 digest. Optional `--archives DIR` and `--blender PATH` arguments select local archive and Blender locations.

```sh
python3 tools/models/prepare_cc0.py
python3 tools/models/prepare_roster.py
```

A Tarmac/Club exterior draws between 4,717 and 12,311 triangles. Raid/Works draws 5,313–12,923. Each MD3 surface stays within 4,096 vertices and 8,192 triangles. The full-detail MD3 loader keeps the two starter chassis once loaded and caches up to three additional chassis for the player, lap ghost and garage preview.

The model test renders all 1,296 combinations of chassis, stage kit, cosmetic kit, tire choice and spring setting. It checks all four tire contact patches, finite coordinates, physical bounds and wheel-tub clearance. It also checks for coincident faces between simultaneously mounted parts on the exported MD3 grid. Damage frames, steering, wheel rotation and livery have separate assertions.

The pedestrian and debris models have a separate VRoid conversion pipeline. [Pedestrian geometry, source licenses and regeneration](pedestrian-models.md).

## Civilian traffic

Regional traffic uses 13 low-poly road-going bodies and 24 body-and-paint combinations. The fleet ranges from the 3.55 m Pika to the 5.72 m Parcel delivery van. Road type and settlement proximity influence which vehicles appear. Each patrol keeps its assigned model and paint throughout a crash.

The civilian shells are built from mirrored cross sections. The Larch has an estate roof, the Nomad places its cab over the front axle, and the Breakwater has a recessed pickup bed. Wheel arches, window frames, lamps and grilles are modeled directly in the body. The ground sampler uses the four wheel positions from the body design. Front, rear and side impacts compress the struck panels and their fittings together. Civilian collision outlines follow the tapered bumpers and contract with crush damage. A sweep of 144 directions on each body and each combination of fully crushed sides found a maximum 8 mm difference between the projected mesh and the collision boundary. The traffic suite also places rotated cars in 320 strikes and near misses using bumper positions taken from the rendered meshes.

Desktop and Quest read the same indexed fleet catalog. Its 13 bodies use 1,306–1,364 triangles each. The 24 intact looks share 31,936 triangles in the renderer’s instance catalog. The packed file takes 233,732 bytes. The loader can regenerate it in memory from the body designs if it finds an older catalog or a failed checksum.

```sh
cmake --build build --target forza_bake_traffic
build/forza_bake_traffic assets assets/traffic/fleet.bin
ctest --test-dir build -R '^forza_traffic$' --output-on-failure
```

![Thirteen civilian traffic bodies at gameplay detail, with alternate paint and crash damage examples](traffic-fleet.jpg)
