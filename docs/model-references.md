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
| Solstice GT | Alexander123’s free coupe Unity package, using the FBX body, metal bumper and wing |
| Breakwater Ute | Original Forma single cab with separate bed sides, ribbed floor, tailgate and bumper |
| Switchback RS | Cinder donor widened and lowered, with individual fender flares, dive planes, front splitter, roof duct and fixed hillclimb wing |
| Outrider Baja | Original raised Forma pickup with open bed, spare wheel, braced cage, side bars and five roof lamps |
| Vector PX | Original Forma closed prototype with pontoon fenders, cockpit bubble, dorsal fin, louvers, floor and wing |

The six imported vehicle collections above are marked CC0 by their authors. Original donor wheels are replaced by the game's steering and spinning units. The PSX atlas and UAZ liveries are converted by clipping the actual donor UV triangles along color-region boundaries. This retains the shapes of the windows, doors, grilles and lights in XR64’s Gouraud renderer. The reference list also links to eubz’s RedCar, which was inspected during donor selection. [Supplied reference list](https://pastebin.com/htysSZ8T) · [Street Racing Car](https://opengameart.org/content/street-racing-car) · [Car VW Corradon](https://opengameart.org/content/car-vw-corradon) · [PSX Style Cars](https://opengameart.org/content/psx-style-cars) · [UAZ 452](https://opengameart.org/content/uaz-452-utility-van-lowpoly) · [Soviet off-road vehicle](https://opengameart.org/content/soviet-military-off-road-vehicle) · [Free coupe](https://opengameart.org/content/3d-car-low-poly-free) · [RedCar](https://opengameart.org/content/redcar).

## Sources studied

The three optimized OpenRally GLBs were opened in Blender in the same three-quarter view. The Bantam Turbo has a blocky cabin, contrasting roof panel, short nose, round auxiliary lamps and short rear overhang. Its normalized width and height are about 0.485 and 0.343 of body length. Those proportions informed the selection of a compact hatch donor and the raid lamp rack. The Phantom B is noticeably lower at 0.261 of body length and has upright endplates on a tall, full-width rear wing. These features informed the Vela’s removable aerofoil and endplates. The Kodiak Raid has deeply contrasting hood graphics and broad dark sill and arch trim, which informed the painted flashes and dark lower edges. Each reference GLB contains a body mesh with wheel openings. The Forzageddon body donors and kit geometry are listed below. [Bantam Turbo GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_bantam_turbo_opt.glb) · [Phantom B GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_phantom_b_opt.glb) · [Kodiak Raid GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_kodiak_raid_opt.glb).

Q3Rally’s Mini MD3 separates the glass, roof, main body, bumpers and lights. Its wheel has 46 rim triangles and 24 tread triangles, and the body identifies four wheel mounting points. Forzageddon uses separate rim and tread surfaces, independently shaded glass and lamps, flat-color race markings and four rotating hubs. The archived QuakeRally five-spoke wheel also informed the open-spoke tarmac wheel design. [Q3Rally Mini body](https://github.com/Q3Rally-Team/q3rally/blob/f6f4e5d3d27d13718af9885b516fc95174cb6a20/baseq3r/models/players/mini/body.md3) · [Q3Rally Mini wheel](https://github.com/Q3Rally-Team/q3rally/blob/f6f4e5d3d27d13718af9885b516fc95174cb6a20/baseq3r/models/players/mini/wheel.md3) · [QuakeRally vehicle and wheel archive](https://www.q3rally.com/quakerally/).

## Equipment and damage

Tarmac uses slim spokes and slicks. Gravel adds smaller rims, block tread, mudflaps and 52 mm of chassis lift. Raid adds larger tread blocks, a skid plate, four auxiliary lamps and 135 mm of chassis lift. Street and loose tire choices can override the standard wheels, and the spring setting raises or lowers the body while the wheels stay on the ground. Club, Sport and Works kits change the foil and brackets. Sport adds side skirts, and Works adds canards, splitter and diffuser vanes. On the starter cars, these kits also change the racing graphics.

![Both starter chassis fitted for Tarmac, Gravel and Raid, with Club, Sport and Works equipment](rally-setups.png)

Each exterior uses 13 MD3 frames with constant vertex order. Frame 0 is intact. Frames 1–3 compress the front, 4–6 the rear, 7–9 the left and 10–12 the right. XR64 combines these displacements independently on the shell, glass, lights and accessories. The front wheels also steer, and each tire spins around its own axle.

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

A Tarmac/Club exterior draws between 3,680 triangles for the Breakwater and 13,972 for the Vela. The Raid/Works range is 4,768–15,192 triangles. Each MD3 surface stays within 4,096 vertices and 8,192 triangles. The model loader keeps the two traffic chassis and the three most recently used additional chassis available as needed. The test suite checks independent deformation, animated wheels, body dimensions, tuning and file budgets for all 16 cars.

The pedestrian and debris models have a separate VRoid conversion pipeline. [Pedestrian geometry, source licenses and regeneration](pedestrian-models.md).
