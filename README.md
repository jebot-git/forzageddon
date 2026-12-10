# Forzageddon

A single-player, seated OpenXR racing prototype for Quest 3. Cinder Vale is a 490 × 490 m industrial district with a paved street grid and a gravel quarry road. You can race the clock, set up traffic pileups, or leave the course and explore. The game uses the XR64 renderer, Gouraud-shaded scenery, and native MD3 models.

![Foundry Circuit, seen from the chase camera](docs/foundry-circuit.png)

## Play on Linux desktop

The v0.2.0 release includes an x86-64 build tested on Ubuntu 26.04 with SDL2, OpenGL, EGL, GLX, X11 and the OpenXR loader installed. Extract the archive and launch the game. Press **G** for the service park or **V** for the cockpit. [Download the Linux build](https://github.com/jebot-git/forzageddon/releases/download/v0.2.0/forzageddon-linux-x86_64.tar.gz)

```sh
tar -xzf forzageddon-linux-x86_64.tar.gz
./forzageddon-linux-x86_64/forzageddon --desktop
```

## Play on Quest 3

Download the development APK from the [prototype release](https://github.com/jebot-git/forzageddon/releases/tag/v0.2.0). With developer mode enabled and the headset authorized for USB debugging, install and launch it with Android platform tools.

```sh
adb install -r forzageddon-quest3.apk
adb shell am start -n io.github.jebotgit.forzageddon/android.app.NativeActivity
```

Sit at the wheel before launch. The cockpit anchors to your initial seated pose. You can lean, look around, and recenter without moving the car. Quest runs the simulation and stereo renderer locally. A steering wheel must deliver standard Android joystick axes and button events to the game. Desktop OpenXR also supports wheels through SDL2. Separate pedals, combined pedals, inversion, deadzones, handbrake, boost, and event navigation are configurable. [Wheel setup and calibration](docs/wheels.md)

| Action | Quest Touch | Desktop keyboard |
| --- | --- | --- |
| Steer | Left stick | A / D or ← / → |
| Throttle / brake, then reverse | Right / left trigger, or right stick up / down | W / S or ↑ / ↓ |
| Handbrake / boost | A / B | Space / Shift |
| Choose an event | X cycles the four modes | 1 circuit, 2 rally, 3 junction, F free drive |
| Recover car | Y | R |
| Replay | Right stick click | Enter |
| Center seat | Left stick click | C in desktop OpenXR |
| Service park and pause | Menu | G or H |
| In service park, change body / setup / paint | X / Y / right stick click | 1 / 2 / 3 |
| Toggle cockpit and chase view | Seated cockpit | V in desktop window |

## Cars and service park

The **Cinder R4** is a short hatchback. The **Vela S2** is a low coupe with a long nose. Open the service park to preview either car, select one of four paint colors and fit a setup. Tarmac has slicks and stiff springs. Gravel raises the car and fits block tread and mudflaps. Raid adds taller tires, long-travel suspension, four auxiliary lamps and a skid plate. Each setup changes tire grip, spring travel and gearing. The two bodies share the same underlying chassis simulation.

A crash can crush the front, rear, left or right side through three damage stages. Several sides can deform at once. The service park shows each panel’s condition. Recovery retains damage, and starting a new event repairs the car. Body, setup and paint carry between events for the current session.

![Blue Vela S2 in the service park with the Raid setup](docs/service-park.png)

## Events

- **Foundry Circuit** runs through seven ordered gates on asphalt with moving traffic. A cleaner second run can beat the ghost of your session best.
- **Switchback Run** follows ten gates through the gravel quarry. Grip, braking distance, weight transfer, and rolling resistance change with the surface. Recovering a car in either timed event adds three seconds.
- **Crash Junction** gives you 45 seconds to score. Checking a traffic car sends the wreck into other vehicles and breakable cargo. Successive crashes within three seconds increase the multiplier. Two launch ramps let you clear movable barriers and tire stacks or land among traffic. Pedestrian impacts award kill and gore points, scatter tumbling MD3 pieces, and leave blood that tires can carry across the road. Frontal hits can splash the windshield in the seated view.
- **Free Drive** starts on Foundry Boulevard. Hold throttle and handbrake at low speed to score a standing burnout. Release the handbrake to launch. Mayhem points replenish boost.

![Switchback Run, captured from the left OpenXR eye on a simulated headset](docs/switchback-openxr.png)

## Build

Clone with the XR64 submodule. The prototype pins upstream main at `40e96de32d41eb778de022a31fd569d4bfc5d523`.

```sh
git clone --recurse-submodules https://github.com/jebot-git/forzageddon.git
cd forzageddon
```

**Quest 3.** On Linux, install Python 3, CMake 3.20+, Ninja, JDK 17+, the Android SDK, and an ARM64 Android NDK. The verified build used NDK 29.0.14206865, SDK platform 36, and Build Tools 36.1.0. Set `ANDROID_HOME` and `JAVA_HOME` to your SDK and JDK. The build downloads and verifies the Khronos Android OpenXR loader, packages the native activity, and signs the APK with your local Android debug key.

```sh
python3 tools/build_quest.py
adb install -r build-quest/forzageddon-quest3.apk
```

**Linux OpenXR and desktop.** Install a C++20 compiler, CMake, Ninja, pkg-config, SDL2 development files (2.0.14+ for the virtual-wheel test), OpenGL, EGL, GLX, X11, and the OpenXR loader development package. A running OpenXR runtime supplies the headset. The default executable tries OpenXR and falls back to a desktop window. Use `--vr` to require a headset, or `--desktop` to launch the chase camera directly.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/forzageddon --desktop
# For a connected OpenXR headset
./build/forzageddon --vr
```

A deterministic offscreen drive runs through the same simulation and produces an XR64 framebuffer capture.

```sh
./build/forzageddon --offscreen --demo --frames 290 --verify-frame --screenshot /tmp/foundry.ppm
```

## Verification and references

The tests exercise four-wheel suspension and tire slip, jump clearance and landing, sectional damage, MD3 setup geometry, chain scoring, pedestrian effects, wheel input, races, and rendering. With traffic active, simulated drives completed all seven circuit gates in 70.17 s and all ten gravel gates in 67.40 s without a collision. Monado’s simulated headset presented 45 stereo frames at 1120 × 1120 per eye. The standalone ARM64 package was built and its signature verified. Physical Quest 3 frame timing, tracking comfort, and particular wheel models still need hardware testing. Wheel support covers input. Force feedback is outside this version. The pinned desktop engine reports its upstream “Iron Soldier XR Foundation” application name in runtime logs. The Quest activity and OpenXR instance identify themselves as Forzageddon.

The two cars, two pedestrians, debris and crate are original Forma MCP meshes. The checked-in MD3 files can be regenerated with `python3 tools/generate_models.py` using Python 3 and npm. The model notes show the OpenRally, QuakeRally and Q3Rally source assets used as references. [Model sources and authoring](docs/model-references.md)

The dashboard uses meshes derived from Barlow Condensed, distributed under the [SIL Open Font License](assets/type/OFL.txt). Implementation notes identify the specific original games, repositories, and behaviors used as references. [Driving references](docs/driving-references.md) · [Crash and pedestrian references](docs/mayhem-references.md) · [XR64 engine](https://github.com/jebot-git/xr-engine)
