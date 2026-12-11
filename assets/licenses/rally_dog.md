# Rally co-driver

The Jack Russell base mesh and rig are **Dog (Low Poly) Rigged** by crownjoshua, dedicated to the public domain under CC0 1.0. Forzageddon poses the dog on the passenger seat, reduces the triangle count, and adds a rally helmet before baking the geometry and colors to a single native MD3 surface. The shipped asset has one static pose and requires no textures or rig at runtime. [OpenGameArt source](https://opengameart.org/content/dog-low-poly-rigged) · [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

To reproduce the bake, download the source `.blend` from OpenGameArt. Its SHA-256 is `48291e9f370e9696a790ff1265b14f7b86b7d496715cdb8f0e4d094b2bc174f2`.

```sh
blender -b --disable-autoexec 'Dog (Jack russel)  Release.blend' --python-exit-code 1 --python tools/models/rally_dog.py
```
