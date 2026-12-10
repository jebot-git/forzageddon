# Forzageddon

A single-player, seated OpenXR racing prototype for Quest 3. Cinder Vale is a 490 × 490 m industrial district with a paved street grid and a gravel quarry road. You can race the clock, set up traffic pileups, or leave the course and explore. The game uses the XR64 renderer, Gouraud-shaded scenery, and native MD3 models.

![Foundry Circuit, seen from the chase camera](docs/foundry-circuit.png)

## Play on Linux desktop

The v0.5.0 release includes an x86-64 build tested on Ubuntu 26.04 with SDL2, OpenGL, EGL, GLX, X11 and the OpenXR loader installed. Extract the archive and launch the game. Press **G** for the service park or **V** for the cockpit. [Download the Linux build](https://github.com/jebot-git/forzageddon/releases/download/v0.5.0/forzageddon-linux-x86_64.tar.gz)

```sh
tar -xzf forzageddon-linux-x86_64.tar.gz
./forzageddon-linux-x86_64/forzageddon --desktop
```

## Play on Quest 3

Download the development APK from the [prototype release](https://github.com/jebot-git/forzageddon/releases/tag/v0.5.0). With developer mode enabled and the headset authorized for USB debugging, install and launch it with Android platform tools.

```sh
adb install -r forzageddon-quest3.apk
adb shell am start -n io.github.jebotgit.forzageddon/android.app.NativeActivity
```

Sit at the wheel before launch. The cockpit anchors to your initial seated pose. You can lean, look around, and recenter without moving the car. Quest runs the simulation and stereo renderer locally. A steering wheel must deliver standard Android joystick axes and button events to the game. Desktop OpenXR also supports wheels through SDL2. Separate pedals, combined pedals, inversion, deadzones, handbrake, boost, and event navigation are configurable. [Wheel setup and calibration](docs/wheels.md)

| Action | Quest Touch | Desktop keyboard |
| --- | --- | --- |
| Steer | Left stick | A / D or ← / → |
| Throttle / brake (automatic reverses at a stop) | Right / left trigger, or right stick up / down | W / S or ↑ / ↓ |
| Handbrake / nitro | A / B | Space / Shift |
| Choose an event | X cycles the four modes | 1 circuit, 2 rally, 3 junction, F free drive |
| Recover car | Y | R |
| Replay | Right stick click | Enter |
| Center seat | Left stick click | C in desktop OpenXR |
| Service park and pause | Menu | G or H |
| In service park, browse cars / stage setup / paint | X / Y / right stick click | 1 or 4 / 2 / 3 |
| Select part / fit part in service park | A or B / left or right grip | ↑ or ↓ / ← or → |
| Cycle workshop, career roster and driver guide | Left stick click | Tab |
| Select automatic / manual | Service park → Shift mode | M or service park → Shift mode |
| Manual downshift / upshift | Left grip / right grip | Q / E |
| Advance time / cycle weather while driving | Driver guide | T / Y |
| Set time / weather with the driver guide open | Left / right grip | Q / E or wheel paddles |
| Toggle cockpit and chase view | Seated cockpit | V in desktop window |

## Cars and service park

The garage has **16 cars**. You start with the **Cinder R4** hatch and the **Vela S2** coupe. The other fourteen range from a vintage tourer and a cabover van to a rally-raid pickup and the Vector PX prototype. Each has a factory engine, mass, drivetrain, gearing, grip and aerodynamic drag. The service park shows rated power, weight and drive layout before you select a car.

![The 16-car roster, ordered as it appears in the garage](docs/vehicle-roster.png)

Press **1 / 4** to browse the cars. An unlocked selection becomes your active car. A locked selection displays its model and the first outstanding requirement. **Tab** cycles between the workshop, career roster and driver guide. On Quest, use **X** to browse and **left stick click** to change pages. On the roster page, A and B step backward and forward.

Career score and race results persist across launches. Earn 500 points for the Larch Estate, finish a circuit for the Meridian 1600, or land an 8 m jump for the Nomad 452. Mechanical and cosmetic upgrades also have unlock conditions. For example, a rally finish unlocks loose-surface tires. Changing to manual shifting is always available. [All car, part and achievement unlocks](docs/career.md)

Choose one of four paint colors and a stage setup. Tarmac has slicks and stiff springs. Gravel raises the car and fits block tread and mudflaps. Raid adds taller tires, long-travel suspension, four auxiliary lamps and a skid plate. Each setup changes tire grip, spring travel and gearing. Customize each chassis further in the workshop. Swap the engine, six-speed gearbox, driven axles (AWD, FWD or RWD) and final drive. Tune the tire compound, spring package, brake bias and steering rack. Fit a Club, Sport or Works body kit independently of the mechanical setup. [Gearing and handling specifications](docs/driving-references.md)

Automatic controls use the brake pedal for reverse at a stop. In manual, shift sequentially through reverse, neutral and six forward gears. The throttle powers the selected gear, and the brake pedal slows the car in either direction. The HUD shows shift mode, gear and RPM. The transmission protects against over-revving on a downshift. The engine sound follows the selected cylinder count and RPM.

A crash can crush the front, rear, left or right side through three damage stages. Several sides can deform at once. The service park shows each panel’s condition. Ordinary recovery retains dents. Recovering a totalled car replaces the chassis. Starting a new event repairs the car. The workshop saves a separate build for each car across events and launches.

![Blue Vela S2 in the workshop with a Sport body kit](docs/service-park.png)

## Cinder Vale conditions

The 18 workshops use brick, corrugated siding, shutters and glazed window bays from a single 256 × 256 texture atlas. The fixed valley uses 19,177 triangles, with 1,390 additional triangles for movable lamps and signs. The sky adds 412. Pavement, gravel, shoulders and paint share one ground mesh through intersections and quarry bends. At night, the low beams illuminate those same surfaces and cast shadows behind vehicles and roadside obstacles.

A full day takes 16 minutes of driving. The sun and moon move over the valley, facades change shade and lighted workshop windows remain visible at night. Clear skies, rain, fog and snow move through the district. Water builds up and drains, and snow lingers after a storm. Each wheel samples the ground beneath it, so a car straddling a gravel verge and wet asphalt can pull to one side under braking. In a straight-line stop from 100 km/h the stock Cinder took 31.8 m on dry asphalt, 43.4 m on saturated asphalt and 71.6 m on snow-covered asphalt. [Handling measurements](docs/driving-references.md)

Press **T** to advance to the next time of day and **Y** to change the forecast. In the paused driver guide, the left paddle or grip advances six-hour presets and the right one selects a settled weather state for immediate comparison. For a repeatable desktop session, launch `./forzageddon --desktop --mode rally --weather rain --hour 7`.

![Cinder Vale in clear afternoon light, rain, night fog and snow](docs/valley-weather.jpg)

## Events

- **Foundry Circuit** runs through seven ordered gates on asphalt with moving traffic. A cleaner second run can beat the ghost of your session best.
- **Switchback Run** follows ten gates through the gravel quarry. Grip, braking distance, weight transfer, and rolling resistance change with the surface. Recovering a car in either timed event adds three seconds.
- **Crash Junction** gives you 45 seconds to score. Checking a traffic car sends the wreck into other vehicles and breakable cargo. Successive crashes within three seconds increase the multiplier. Two launch ramps let you clear movable barriers and tire stacks or land among traffic. Pedestrian impacts award kill and gore points, scatter tumbling MD3 pieces, and leave blood that tires can carry across the road. Frontal hits can splash the windshield in the seated view. Witnesses scatter from a nearby impact when they can see it. Each pedestrian leaves six pieces from their own model, including their hair and clothing. Lamps and signposts bend on contact and can break loose under a harder strike by the player or a moving wreck.
- **Free Drive** starts on Foundry Boulevard. Hold throttle and handbrake at low speed to score a standing burnout. Release the handbrake to launch. Tire spin earns nitro.

![Switchback Run, captured from the left OpenXR eye on a simulated headset](docs/switchback-openxr.png)

## Total losses

A hard impact can total the player car or a traffic vehicle. Several smaller hits can also exhaust the chassis, even after a panel reaches its final deformation stage. A light traffic check can still send a rival spinning with enough momentum to cause a pileup.

A total loss produces a fireball, sparks, flying bodywork and trailing smoke. The scorched wreck keeps its momentum. The blast can push nearby vehicles and cargo or finish off another damaged car. Each destroyed traffic car earns a one-time 300-point bonus multiplied by the current crash chain.

When **CAR TOTALLED** appears, use **R**, Touch **Y**, or the wheel’s recover button to get moving again. In timed races recovery returns you to the last checkpoint and adds three seconds. The driver guide and workshop show remaining body integrity after damage.

![A stock Cinder totals oncoming traffic on Foundry Circuit](docs/total-loss.webp)

## Nitro

Hold **Shift**, Touch **B**, or the wheel’s boost button while accelerating in a forward gear. Nitro adds 60% engine torque, so the extra power still goes through the selected drivetrain and tire contact patches. Earn charge from near misses, approaching oncoming traffic, drifts, airtime, takedowns and wheelspin. Parking does not refill the tank.

To chain a Burnout, start with a full tank and keep nitro held for one complete burn, about 4.2 seconds. Fill the second **CHAIN** gauge by earning 30% of a tank in stunts during that burn. A successful chain immediately awards another full tank and 100 burnout points per chain level, up to 800 per refill. An early release banks what you earned. A hard wall impact breaks the chain and costs 22% of a tank. These rules combine traffic-check rewards with full-tank chaining. [Burnout Revenge manual](https://db.hfsplay.fr/files/2020/06/02/Burnout_Revenge_2005_Electronic_Arts_US_p3T5A2S.pdf) · [Burnout Paradise Remastered manual, Speed boost](https://eaassets-a.akamaihd.net/eahelp/manuals/burnout-paradise-remastered-manual_switch_en-gb.pdf#page=17)

![A full nitro refill and two-car crash chain on Foundry Circuit](docs/nitro.png)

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

Fifteen automated tests cover destruction, blast audio, headlight occlusion, road geometry, nitro, shifting, garage saves, four-wheel handling, MD3s, pedestrians, wheel input, races and rendering. With traffic active, simulated drives completed all seven circuit gates in 70.45 s and all ten gravel gates in 67.66 s without a collision. A Vector PX run in Monado presented 100 stereo frames at 1120 × 1120 per eye. The standalone ARM64 package was built and its signature verified. Physical Quest 3 frame timing, tracking comfort, and particular wheel models still need hardware testing. Wheel support covers input. Force feedback is outside this version. The pinned desktop engine reports its upstream “Iron Soldier XR Foundation” application name in runtime logs. The Quest activity and OpenXR instance identify themselves as Forzageddon.

The car bodies use CC0 meshes from the supplied OpenGameArt list. Both pedestrian meshes use pixiv’s CC0 VRoid hair samples. The authoring notes document sources, licenses, and the conversion to animated MD3. Gameplay and builds use the baked files in `assets/`. [Car sources and authoring](docs/model-references.md) · [Pedestrian sources and authoring](docs/pedestrian-models.md)

The dashboard uses meshes derived from Barlow Condensed, distributed under the [SIL Open Font License](assets/type/OFL.txt). Implementation notes identify the specific original games, repositories, and behaviors used as references. [Driving references](docs/driving-references.md) · [Crash and pedestrian references](docs/mayhem-references.md) · [XR64 engine](https://github.com/jebot-git/xr-engine)
