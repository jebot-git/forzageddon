# Pedestrian models

The marshal and spectator use meshes from pixiv’s VRoid Studio beta hair samples. Pixiv lists both HairSample models under the CC0 1.0 Universal dedication. Both downloaded VRMs also identify their license as CC0 and permit violent and commercial use in their embedded VRM 0.x metadata. [Pixiv’s sample-model terms](https://vroid.pixiv.help/hc/en-us/articles/4402614652569-Do-VRoid-Studio-s-sample-models-come-with-conditions-of-use) · [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

| Runtime actor | Source download | SHA-256 of source VRM |
| --- | --- | --- |
| Marshal | [HairSample_Male.vrm](https://raw.githubusercontent.com/madjin/vrm-samples/e16eb187100149a315ad92c3c9968f1d5baa6c7d/vroid/beta/HairSample_Male.vrm) | `7aeca142dabbc26ba0f5b9c998c8f3cb6df341287d67788427ac837223785a3f` |
| Spectator | [HairSample_Female.vrm](https://raw.githubusercontent.com/madjin/vrm-samples/e16eb187100149a315ad92c3c9968f1d5baa6c7d/vroid/beta/HairSample_Female.vrm) | `adfd242317aaabc773f31f7fff7b013979fbb5baa47e97427a78913d9cb4e979` |

![The marshal and spectator alongside their individual six-piece collision debris, rendered in XR64](pedestrians.png)

Nearby pedestrians can see an approaching car, flinch and sprint out of its path. Witnesses facing a runover can react up to 46 m away. Walls and intervening terrain block the sight line. The panic sequence blends back into the walking patrol.

![Outfit colours, garment patterns and the flinch and sprint poses on both pedestrian bodies, captured in XR64](pedestrian-panic.jpg)

## Conversion

The converter poses the source skeleton and reduces each material using a combination of the spread-arm bind pose and an articulated pose. Each reduced vertex follows a triangle from its own connected edge-collapse neighborhood. Shared high-strain folds receive an additional skin sample on their common edge. This keeps shoe, sleeve and skirt vertices with the limb that moves them. The converter welds identical motion trajectories and removes coincident and collapsed faces on the MD3 coordinate grid.

The two walking poses, planted idle, raised-arm flinch and four-phase sprint share one set of triangle indices. Feet meet the ground at each authored pose. The game advances the gait according to distance traveled. Both bodies and every detached piece have referenced vertices, distinct nondegenerate faces and normalized shading normals in every authored frame. Across the two bodies, the largest increase in edge length from idle fell from 35.1 cm to 7.8 cm. The original bakes had 80 edges that stretched by more than 10 cm.

| File in `assets/` | Triangles per frame | MD3 frames |
| --- | --- | --- |
| `marshal.md3` | 1,807 from 24,858 | 8 |
| `spectator.md3` | 1,796 from 27,068 | 8 |

Eight outfits combine jacket, coat and trouser colors with twill, plaid or stripes. Six hair colors and five complexions give each body 240 appearances. The spawn position selects the appearance consistently across restarts. Hair, scalp and skin retain the model’s vertex shading. Eyes, lips and brows keep their own colors. Garment texture coordinates are baked in the neutral body pose and stay attached as the character moves. The six pieces from an impact keep the victim’s coloring, fabric coordinates, hairstyle and individual left and right limbs.

A pedestrian who can see an approaching car on a collision course may flinch, then sprint sideways. A runover witnessed within 46 m can send a roadside crowd running. Walls and intervening hills block sight, and pedestrians beyond 9 m must face the incident. Fleeing pedestrians steer around solid obstacles and resume their walks from the place they reach.

![In-game collision captures of the spectator (top) and marshal (bottom), before impact and a quarter second later](pedestrian-impacts.jpg)

| Body region | Marshal mesh | Spectator mesh |
| --- | --- | --- |
| Head | `gib_head.md3` | `spectator_gib_head.md3` |
| Torso | `gib_torso.md3` | `spectator_gib_torso.md3` |
| Left arm | `gib_arm.md3` | `spectator_gib_arm.md3` |
| Right arm | `gib_right_arm.md3` | `spectator_gib_right_arm.md3` |
| Left leg | `gib_leg.md3` | `spectator_gib_leg.md3` |
| Right leg | `gib_right_leg.md3` | `spectator_gib_right_leg.md3` |

Skin weights assign triangles to the six pieces. The jacket hem and skirt stay attached to the torso. Each connected cut follows its actual boundary edges and receives a cap, including the thigh openings under the skirt. The converter centers each piece and records its original center and half-extents in `src/pedestrian_shapes.inc`. The simulation uses those dimensions for spawn positions, rotation and ground contact.

## Pedestrian contact

The baker takes the triangle indices and eight quantized pose positions directly from the render mesh for `src/pedestrian_contact.inc`. Physics interpolates the same pose frames as the renderer, including the transition from the final sprint frame to the first. Once a moving car or loose object is close enough and has at least 4 m/s of relative horizontal speed, the simulation tests its swept footprint and height against the posed triangles. The vehicle follows the player's pitch and roll, or the road attitude of a traffic wreck. Swept bounds reject groups of up to 24 pedestrian triangles before the precise test. Empty space beside bent legs and under raised arms can be passed without a hit.

An independent test clips both MD3s to a narrow rectangular probe, comparing contact times and clearances across all eight poses, three intermediate poses and different headings. All 494 contacts and 1,508 clearances agreed with the simulation. The same test exercises high- and low-speed crossings through the live scoring code.

## Rebuild

From the repository root, run the converter with its pinned Python dependencies, then check the baked set with the XR64 asset test.

```sh
uv run --python 3.12 tools/pedestrians/bake.py
ctest --test-dir build -R '^forza_(models|pedestrian_contact)$' --output-on-failure
```

The converter caches the two raw VRMs in `~/.cache/forzageddon/pedestrians/` and verifies their SHA-256 hashes and embedded metadata before conversion. For offline baking, prepopulate this directory or pass `--cache DIRECTORY` containing the two files named above. Use `--output DIRECTORY --profiles FILE --contact-mesh FILE` to bake a comparison set and its physics profile. The game loads the checked-in MD3s directly.
