# Pedestrian models

The marshal and spectator use meshes from pixiv’s VRoid Studio beta hair samples. Pixiv lists both HairSample models under the CC0 1.0 Universal dedication. Both downloaded VRMs also identify their license as CC0 and permit violent and commercial use in their embedded VRM 0.x metadata. [Pixiv’s sample-model terms](https://vroid.pixiv.help/hc/en-us/articles/4402614652569-Do-VRoid-Studio-s-sample-models-come-with-conditions-of-use) · [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

| Runtime actor | Source download | SHA-256 of source VRM |
| --- | --- | --- |
| Marshal | [HairSample_Male.vrm](https://raw.githubusercontent.com/madjin/vrm-samples/e16eb187100149a315ad92c3c9968f1d5baa6c7d/vroid/beta/HairSample_Male.vrm) | `7aeca142dabbc26ba0f5b9c998c8f3cb6df341287d67788427ac837223785a3f` |
| Spectator | [HairSample_Female.vrm](https://raw.githubusercontent.com/madjin/vrm-samples/e16eb187100149a315ad92c3c9968f1d5baa6c7d/vroid/beta/HairSample_Female.vrm) | `adfd242317aaabc773f31f7fff7b013979fbb5baa47e97427a78913d9cb4e979` |

![The marshal and spectator alongside their individual six-piece collision debris, rendered in XR64](pedestrians.png)

## Conversion

The converter reads the original indexed meshes, skin weights and skeletons. It poses the arms and legs for two opposing walking strides, filters transparent and hidden geometry, and reduces each garment, hair and face material with quadric mesh decimation. Each walking frame uses the same triangle indices. Surface names select the XR64 Gouraud palette for the marshal’s ochre jacket and the spectator’s teal coat.

| File in `assets/` | Triangles per frame | Animation |
| --- | ---: | --- |
| `marshal.md3` | 1,912 from 24,858 | 2 walking frames |
| `spectator.md3` | 1,912 from 27,068 | 2 walking frames |

Each collision selects the six-piece set cut from the struck model. The spectator retains her teal coat and twin-tail hair, and the marshal retains his ochre jacket.

![In-game collision captures of the spectator (top) and marshal (bottom), before impact and a quarter second later](pedestrian-impacts.jpg)

| Body region | Marshal mesh | Spectator mesh |
| --- | --- | --- |
| Head | `gib_head.md3` | `spectator_gib_head.md3` |
| Torso | `gib_torso.md3` | `spectator_gib_torso.md3` |
| Left arm | `gib_arm.md3` | `spectator_gib_arm.md3` |
| Right arm | `gib_right_arm.md3` | `spectator_gib_right_arm.md3` |
| Left leg | `gib_leg.md3` | `spectator_gib_leg.md3` |
| Right leg | `gib_right_leg.md3` | `spectator_gib_right_leg.md3` |

Skin weights assign the mesh to anatomical regions in the neutral pose. The converter closes the exposed garment seams with maroon triangles, centers each piece and records its original center and half-extents in `src/pedestrian_shapes.inc`. The simulation uses the selected geometry’s dimensions for spawn positions, rotation and ground contact.

## Rebuild

From the repository root, run the converter with its pinned Python dependencies, then check the baked set with the XR64 asset test.

```sh
uv run --python 3.12 tools/pedestrians/bake.py
./build/forza_test_models assets
```

The converter caches the two raw VRMs in `~/.cache/forzageddon/pedestrians/` and verifies their SHA-256 hashes and embedded metadata before conversion. For offline baking, prepopulate this directory or pass `--cache DIRECTORY` containing the two files named above. Use `--output DIRECTORY --profiles FILE` to bake a comparison set and its physics profile. The game loads the checked-in MD3s directly.
