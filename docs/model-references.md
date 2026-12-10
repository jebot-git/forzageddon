# Vehicle and character models

Forzageddon’s Cinder R4 is a short hatch with an upright tail and a roof-edge wing. The Vela S2 has a longer nose, a low canopy, a rear deck and a bridge wing. Both use a 2.60 m visual wheelbase, close to the 2.64 m simulated wheelbase.

![Hatch and coupe models in the Tarmac, Gravel and Raid setups, from left to right](rally-setups.png)

![Compound damage on a Raid car with compressed bodywork, displaced lamps and a buckled side](raid-damage.png)

## Sources studied

The three optimized OpenRally GLBs were opened in Blender in the same three-quarter view. The Bantam Turbo has a blocky cabin, contrasting roof panel, short nose, round auxiliary lamps and short rear overhang. Its normalized width and height are about 0.485 and 0.343 of body length. Those proportions informed the Cinder’s roofline and the raid lamp rack. The Phantom B is noticeably lower at 0.261 of body length and has upright endplates on a tall, full-width rear wing. These features informed the Vela’s wedge and tarmac wing. The Kodiak Raid has deeply contrasting hood graphics and broad dark sill and arch trim, which informed the painted flashes and dark lower edges. Each reference GLB contains a body mesh with wheel openings. The authoring files in this repository define new meshes and dimensions. [Bantam Turbo GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_bantam_turbo_opt.glb) · [Phantom B GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_phantom_b_opt.glb) · [Kodiak Raid GLB](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/public/models/vehicles/car_kodiak_raid_opt.glb).

Q3Rally’s Mini MD3 separates the glass, roof, main body, bumpers and lights. Its wheel has 46 rim triangles and 24 tread triangles, and the body identifies four wheel mounting points. Forzageddon uses separate rim and tread surfaces, independently shaded glass and lamps, flat-color race markings and four rotating hubs. The archived QuakeRally five-spoke wheel also informed the open-spoke tarmac wheel design. [Q3Rally Mini body](https://github.com/Q3Rally-Team/q3rally/blob/f6f4e5d3d27d13718af9885b516fc95174cb6a20/baseq3r/models/players/mini/body.md3) · [Q3Rally Mini wheel](https://github.com/Q3Rally-Team/q3rally/blob/f6f4e5d3d27d13718af9885b516fc95174cb6a20/baseq3r/models/players/mini/wheel.md3) · [QuakeRally vehicle and wheel archive](https://www.q3rally.com/quakerally/).

## Authoring and runtime

The editable Forma-Pipe profiles live in `tools/models/`. The Python baker adds repeated parts, calls the pinned Forma MCP server over stdio JSON-RPC, and exports each scene to a temporary GLB. The server identifies itself as `forma-mcp 0.4.6`. The baker preserves named parts and applies GLB node transforms, builds animation frames, and writes standard IDP3 v15 files that XR64 reads directly. Building and playing the game uses the checked-in MD3s. [Forma 0.4.6 package](https://www.npmjs.com/package/forma-3d/v/0.4.6).

To regenerate with Python 3 and Node.js/npm, run the following command at the repository root. The optional `--forma-mcp PATH` argument selects an existing 0.4.6 installation.

```sh
python3 tools/generate_models.py
```

- **Tarmac** uses low ride height, five pairs of slim spokes, slick polygon tyres and a wide wing.
- **Gravel** raises the sprung body 52 mm and adds smaller rims, block tread, mudflaps and a shorter wing.
- **Raid** raises the body 135 mm, increases tyre size and tread depth, and adds a roof rack, four lamps and an angled skid plate.
- **Damage** uses 13 frames per car. Frame 0 is intact. Frames 1–3 crush the front, 4–6 the rear, 7–9 the left side and 10–12 the right side. The renderer combines the requested vertex displacements with independent front-wheel steering and wheel rotation. Glass, lights and trim follow their panels. Body paint can change independently of tyres, glass and lamps.
- **Pedestrians** include a capped high-visibility marshal and a spectator wearing a coat, scarf, hat and satchel. Both have two authored gait extrema that the engine interpolates. Head, torso, arm and leg debris use separately centered MD3s with exposed stylized cut surfaces, so each piece can tumble around its own center.
