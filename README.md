# Forzageddon

An open-world racing and rally game for desktop and seated OpenXR on Quest 3. Explore 287 km of roads and forest tracks across the Dyfi valleys, four linked Welsh rally venues and an adapted Cardiff street district. The fictional Cinder Vale industrial district connects to the Welsh road network and retains its crash junction, traffic and quarry. The game uses XR64, Gouraud-shaded scenery and native MD3 vehicles.

![Welsh rally region map with the Great Orme stage selected](docs/dyfi-map.png)

On a normal launch, choose **Drive** to enter free drive with your saved car, or **Workshop** to change its setup first. On desktop, click a menu item or use the arrow keys and Enter. A gamepad uses D-pad up/down and A. With a wheel, steer to select a row, press the accelerator to choose, and press the brake to go back. In VR, highlight a row with X/Y or the left stick. Press A or the right trigger to choose, and B or the left trigger to go back. **Steering** switches between thumbstick driving and the tracked wheel. Escape on desktop or the VR Menu button reopens the menu while driving. The **Radio** row shows the local station. Select it to turn the radio on or off. The garage saves this setting for the next drive. Explicit `--mode`, `--garage`, `--map`, `--service`, `--seat-view`, and `--demo` launches go straight to their requested view.

The car radio tunes automatically as you drive. Cinder Vale has power pop, Dyfi has grunge and punk, Great Orme has coastal lo-fi, Mydroilyn has guitar jazz, Nant y Moch has night-driving synth, and Y Diafol has phonk. Each station cycles two full HoliznaCC0 recordings bundled as XR64 MOP1 scores for offline play. Radio volume drops during co-driver calls. Open the main menu to see the station and track or switch the radio off for your profile. The region map shows the station serving a selected destination. [Station playlists and music credits](assets/licenses/regional-radio.md)

Choose **Connect to Server** from the main menu, enter a hostname or IPv4 address with an optional port, and connect to share free drive or a Cardiff race with up to seven other drivers. Solo driving, events and the garage are available offline. [Multiplayer setup](#online-free-drive-and-cardiff-races)

## Play on Linux OpenXR

Extract the x86-64 archive and launch with an active OpenXR runtime. The Linux client needs SDL2, libopus, OpenGL, EGL, GLX, X11 and the OpenXR loader. Use `--desktop` to play on a monitor. [Download the Linux build](https://github.com/jebot-git/forzageddon/releases/download/v0.7.0/forzageddon-linux-x86_64.tar.gz)

```sh
tar -xzf forzageddon-linux-x86_64.tar.gz
./forzageddon-linux-x86_64/forzageddon --vr
```

## Play on Windows OpenXR

Extract the entire x86-64 ZIP before launching `forzageddon.exe`. Select the active OpenXR runtime in your headset software. The executable accepts `--vr` to require a headset and `--desktop` for monitor play. [Download the Windows build](https://github.com/jebot-git/forzageddon/releases/download/v0.7.0/forzageddon-windows-x86_64.zip)

## Online free drive and Cardiff races

Use matching protocol 4 clients and a dedicated server. One server accommodates eight drivers across free drive and the four Cardiff courses. Free-drive cars pass through one another. Drivers entering a race share the track with the entrants in that heat. Nearby cars show the driver’s name, icon and registration. [Two clients driving in Cinder Vale](docs/online-free-roam.jpg)

**Race in Cardiff.** From **Connect to Server**, choose **Cardiff Races** and select a course. The first entrant hosts. Once at least two drivers join the same course, the host confirms to start a three-second countdown. At a Cardiff race sign, Tab on desktop, the wheel’s page button or X on Touch also enters the online grid. The normal confirm button at the sign starts a solo run. Drivers can take down one another and compete for the same six AI rivals. A shared rival awards points once per heat. Finishers rank by takedown points, with elapsed time including penalties breaking ties.

**Run the dedicated service.** Use a Linux host with a publicly reachable IPv4 address or hostname and allow inbound UDP on the service port (default 29597). From a checkout with the XR64 submodule initialized, build the server with a C++20 toolchain and CMake. The server-only build fetches pinned dependencies as needed.

```sh
cmake -S . -B build-server -DFZ_SERVER_ONLY=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-server --target forzageddon-server
./build-server/forzageddon-server --port 29597
```

**Choose a server.** Enter the operator’s address under **Connect to Server**. The default UDP port is 29597. Desktop and Quest remember the chosen endpoint. For a preset address, desktop builds accept `-DFZ_ONLINE_ENDPOINT=race.example.org:29597` and Quest builds accept the option below. Replace `race.example.org` with your service hostname.

```sh
FZ_ONLINE_ENDPOINT=race.example.org:29597 ./build/forzageddon --desktop --online
FZ_ONLINE_ENDPOINT=race.example.org:29597 ./build/forzageddon --vr --online
python3 tools/build_quest.py --online-endpoint race.example.org:29597
```

Wait for the room count, then choose **Drive** for free drive or **Cardiff Races** to race. Use the server menu to disconnect or switch servers. Solo play works offline. [Protocol evaluation and convoy design](docs/multiplayer-evaluation.md)

## Driver profiles

Open **Driver Profile** from the main menu to choose or create a driver. Each driver has a public name of up to 20 printable ASCII characters, one of eight icons, and a rear registration plate of up to eight characters. Plates accept uppercase letters, digits, spaces and hyphens. Each profile keeps its own vehicles, tuning, unlocks, discoveries, personal bests and driving statistics. The original garage belongs to the first driver. Distance, moving time and top speed accumulate from the upgrade onward. Online peers receive the public identity and the car’s appearance; career progress and statistics stay on the device.

## Play on Quest 3

Enable developer mode and authorize the headset for USB debugging. Install and launch the standalone build with Android platform tools. [Download the Quest 3 APK](https://github.com/jebot-git/forzageddon/releases/download/v0.7.0/forzageddon-quest3.apk)

```sh
adb install -r forzageddon-quest3.apk
adb shell am start -n io.github.jebotgit.forzageddon/.WheelActivity
```

The v0.7.0 APK uses the same signing key as the December 11 Quest Pro test build. The public v0.6.0 APK used a different key, so Android cannot install v0.7.0 over that release. Uninstalling v0.6.0 deletes its local app data. Back up any profiles or recordings you want to keep before replacing v0.6.0.

Sit at the wheel before launch. The cockpit anchors to your initial seated pose. You can lean, look around, and recenter without moving the car. Quest runs the simulation and stereo renderer locally. The experimental standalone G29 driver reads a USB-connected wheel and sends steering force feedback. Other wheels can supply standard Android joystick events. Linux desktop and PCVR support SDL gamepads with rumble and wheels with compatible force feedback. A rig profile can map separate steering, pedal, H-pattern shifter and analog handbrake devices. [Wheel setup and calibration](docs/wheels.md)

| Action | Quest Touch | Desktop keyboard |
| --- | --- | --- |
| Steer | Left stick, or squeeze either grip and turn the tracked wheel | A / D or ← / → |
| Throttle / brake (automatic reverses at a stop) | Right / left trigger, or right stick up / down | W / S or ↑ / ↓ |
| Handbrake / nitro | A / B | Space / Shift |
| Pin an event in free drive | X cycles event destinations | N cycles discovered events, 1 circuit, 2 rally, 3 junction |
| Leave an active event | X, then A or right trigger | F, then Enter |
| Recover car | Y | R |
| Enter a nearby event, confirm solo entry, or service at a garage | X at the sign, then A or right trigger to confirm entry | Enter |
| Open region map | Menu → Workshop, then X to cycle to the map page | B |
| Pin previous / next destination on the map | Left / right grip | ↑ / ↓ |
| Pin selected event or travel to selected garage from the map | A or right trigger | Enter |
| Center seat | Left stick click | C in desktop OpenXR |
| Open main menu / open workshop / open driver guide | Menu / Menu → Workshop / X to cycle workshop pages | Esc / G / H |
| In service park, browse cars / stage setup / paint | Right stick left/right / Y / A or right trigger | 1 or 4 / 2 / 3 |
| Select part / change option | Left stick up/down / left or right grip | ↑ or ↓ / ← or → |
| Rotate showroom car | Left stick left/right or physical wheel | Drag the preview, A / D, or physical wheel |
| Leave workshop | B, left trigger or Menu | Esc or click Back |
| Cycle workshop, career roster, driver guide and region map | X | Tab |
| Select automatic / manual | Service park → Shift mode | M or service park → Shift mode |
| Manual downshift / upshift | Left grip / right grip, or left stick down / up with tracked steering | Q / E |
| Advance time / cycle weather while driving | Driver guide | T / Y |
| Set time / weather with the driver guide open | Left / right grip | Q / E or wheel paddles |
| Toggle cockpit and chase view | Seated cockpit | V in desktop window |

During circuit races, amber chevrons follow the road to the next gate. The cockpit’s **GATE** dial points along the approach. In chase view, the race display shows the direction and remaining distance.

## Explore the Welsh rally region

The 28 events include seven circuits, seven point-to-point rallies, seven burnout score attacks, a drag sprint, a time attack, a ramp trial, two urban takedown races and two drift takedown races. All seven rallies follow Welsh competition roads. Three Bulldog Rally sections run in their Dyfi locations. Four more Welsh sections retain their full-scale road geometry, north orientation and local terrain, and are linked to Dyfi by in-game access roads. [Route sources and terrain](data/region/README.md)

A new garage profile shows Foundry Circuit, Great Orme 2011 Section, Crash Junction and the service garages. Drive within 55 metres of another event grid in Free Drive to discover it. The game saves discovered events and adds them to the map and waypoint shortcuts. Open the region map and select a known start or garage. The highlighted approach follows the road network from your car and updates as you drive. The map also shows the selected regional race course. Press **Enter** on a race to pin it, then drive to its roadside sign. Stop within 10 metres and press **Enter** to inspect the event. **Enter** starts the solo run and **Esc** backs out. All event types use this entry flow. The results screen returns you to free drive where you finished. Selecting a garage on the map still offers fast travel. Garages repair the car and open the workshop. The race flags and canopies use models from Kenney’s CC0 Racing Kit. [Kenney Racing Kit](https://kenney.nl/assets/racing-kit)

In Cardiff free drive, civilian cars follow the city streets and pedestrians walk the paved sidewalks. An active Cardiff race closes the course to civilian traffic and places spectators along the route. The main roads carry two lanes. Narrow paved lanes and gravel tracks have distinct shoulders, with wheel tracks that follow the bends. Shingle banks mark river edges. Village streets have walkers on clear verges. In Cardiff free drive, pedestrians patrol sidewalks throughout the city, and civilian cars use the connected street network and keep left at junctions. Distant city cars continue their routes at a reduced update rate. Free drive mixes small hatchbacks, estates, saloons and delivery vans around towns, with utility vehicles patrolling suitable gravel roads. The 13 civilian body styles have purpose-built low-poly shells and 24 paint combinations. A wreck keeps its body and paint, and its panels crush on the side that took the hit. [Civilian fleet gallery](docs/traffic-fleet.jpg)

Terrain, road surfaces, trees, buildings and service props stream in 256 m chunks. Detail meshes are prepared off the render thread for a moving 5 × 5 neighborhood, with elevation geometry available while they load. A two-chunk ring beyond that neighborhood draws the distant hills on desktop and Quest. Its baked MARTINI tiles stay within 2 m of the driving terrain. Tiles that fail validation use the native terrain facets. Each eye tests which batches are in view and which are fully hidden by opaque scenery. Driving surfaces, race gates and building collisions are available independently of visual loading.

![Driving on the regional road network in XR64](docs/dyfi-drive.jpg)

## Cars and service park

The garage has **16 cars**. You start with the **Cinder R4** hatch and the **Vela S2** coupe. The other fourteen range from a vintage tourer and a cabover van to a rally-raid pickup and the Vector PX prototype. Each has a factory engine, mass, drivetrain, gearing, grip and aerodynamic drag. The service park shows rated power, weight and drive layout before you select a car.

![The 16-car roster, ordered as it appears in the garage](docs/vehicle-roster.png)

Choose **Workshop** from the main menu, press **G** during a drive, or stop at a service garage and press **Enter**. The drive pauses while you work. Drag the car on the turntable to see a change from either side. **Back** returns to the menu or the drive you came from.

Browse the 16 cars with **1 / 4** or the arrows beside the car name. Choosing an owned car makes it active. A locked car shows its factory build and next unlock requirement. Choose **Powertrain**, **Chassis** or **Body**, select a part, then use the option arrows. Available parts fit immediately and save to that car. You can inspect a locked option and its unlock condition while keeping the fitted part. Use the stage and paint controls below the car to change its appearance.

**Tab** cycles through the workshop, career roster, driver guide and region map. On Quest, move the right stick left/right to browse cars in the workshop. Press **X** to change pages. Use the grips to step through the career roster.

Career score and race results persist across launches. Earn 500 points for the Larch Estate, finish a circuit for the Meridian 1600, or land an 8 m jump for the Nomad 452. Mechanical and cosmetic upgrades also have unlock conditions. For example, a rally finish unlocks loose-surface tires. Changing to manual shifting is always available. [All car, part and achievement unlocks](docs/career.md)

Choose one of four paint colors and a stage setup. Tarmac has slicks and stiff springs. Gravel raises the car and fits block tread and mudflaps. Raid adds taller tires, long-travel suspension, four auxiliary lamps and a skid plate. Each setup changes tire grip, spring travel and gearing. Customize each chassis further in the workshop. Swap the engine, six-speed gearbox, driven axles (AWD, FWD or RWD) and final drive. Tune the tire compound, spring package, brake bias and steering rack. The anti-roll bar setting changes how the front and rear axles share cornering loads. Stage Balance and Front Stiff are available immediately. Your first circuit or rally finish unlocks Rear Stiff. The axle differential defaults to Stage LSD. Open is available immediately, and your first rally finish unlocks Tight LSD. Fit a Club, Sport or Works body kit independently of the mechanical setup. [Gearing and handling specifications](docs/driving-references.md)

Automatic controls use the brake pedal for reverse at a stop. In manual, shift sequentially through reverse, neutral and six forward gears. The throttle powers the selected gear, and the brake pedal slows the car in either direction. The chase HUD shows shift mode, gear and RPM. In the cockpit, read speed, gear and engine RPM on the instrument panel. Its redline follows the installed engine. Each cabin places the driver, dashboard and windshield against its own exterior hull. Two side mirrors and the interior rearview mirror show the road behind you. The transmission protects against over-revving on a downshift. The engine mix follows the fitted motor, RPM and throttle. Each grounded tire contributes its own road, gravel or grass sound. In reverse the gearbox whine follows driven-wheel speed. [Recording sources and licenses](assets/licenses/driving-audio.md)

A crash can crush the front, rear, left or right side through three damage stages. Several sides can deform at once. The service park shows each panel’s condition. Ordinary recovery retains dents. Recovering a totalled car replaces the chassis. Starting a new event repairs the car. The workshop saves a separate build for each car across events and launches.

![Vela S2 on the garage turntable with its powertrain options open](docs/service-park.png)

## Cinder Vale conditions

The 18 workshops use brick, corrugated siding, shutters and glazed window bays from a single 256 × 256 texture atlas. Lamps and signs remain movable within the streamed district. Pavement, gravel, shoulders and paint share one ground mesh through intersections and quarry bends. At night, the low beams illuminate those same surfaces and cast shadows behind vehicles and roadside obstacles.

A full day takes 16 minutes of driving. The sun and moon move over the valley, facades change shade and lighted workshop windows remain visible at night. Clear skies, rain, fog and snow move through the district. Water builds up and drains, and snow lingers after a storm. Each wheel samples the ground beneath it, so a car straddling a gravel verge and wet asphalt can pull to one side under braking. In a straight-line stop from 100 km/h the stock Cinder took 31.8 m on dry asphalt, 43.4 m on saturated asphalt and 71.6 m on snow-covered asphalt. [Handling measurements](docs/driving-references.md)

Press **T** to advance to the next time of day and **Y** to change the forecast. In the paused driver guide, the left paddle or grip advances six-hour presets and the right one selects a settled weather state for immediate comparison. For a repeatable desktop session, launch `./forzageddon --desktop --mode rally --weather rain --hour 7`.

![Cinder Vale in clear afternoon light, rain, night fog and snow](docs/valley-weather.jpg)

## Events

- **Foundry Circuit** runs through seven ordered gates on closed asphalt roads. A cleaner second run can beat the ghost of your session best.
- **Great Orme 2011 Section** follows the tarmac of Marine Drive above the coast. Grip, braking distance, weight transfer, and rolling resistance change with the surface. Recovering a car in a timed event adds three seconds.
- **Drag** times a standing-start sprint to the finish. **Time attack** times a short course through ordered gates. The **stunt trial** requires a qualifying ramp landing before the finish gate counts.
- Timed courses close to ordinary road traffic. Spectators and barriers line the active course. Striking a spectator adds five seconds. Course equipment can also incur a time penalty. The finish clock includes penalties, and driving incidents earn no career or event points during a timed run.
- **Crash Junction** gives you 45 seconds to score. Checking a traffic car sends the wreck into other vehicles and breakable cargo. Successive crashes within three seconds increase the multiplier. Crash Junction starts on the Foundry connector, with oncoming traffic and breakable targets. Pedestrian impacts award kill and gore points, scatter tumbling MD3 pieces, and leave blood that tires can carry across the road. Frontal hits can splash the windshield in the seated view. Witnesses scatter from a nearby impact when they can see it. Each pedestrian leaves six pieces from their own model, including their hair and clothing. Lamps and signposts bend on contact and can break loose under a harder strike by the player or a moving wreck.
- **Urban and drift takedown races** put six rivals on a closed course. Pass the gates in order and take down rivals for 1,000 points each. Drift races award 2,000 for a takedown during a forward slide or within 0.75 seconds of straightening up. The highest score sets the record. Finish time, including penalties, breaks ties.
- **Regional score attacks** use the same 45-second clock and track each site's best score separately. Paved sites around the valley give you space for standing burnouts, approaching traffic, and breakable targets.
- **Free Drive** starts on Foundry Boulevard. Hold throttle and handbrake at low speed to score a standing burnout. Release the handbrake to launch. Tire spin earns nitro.

![Desktop cockpit views in eight of the sixteen cars at the Great Orme start](docs/driver-seat.jpg)

## Replays

Free drive records the latest two minutes. Event recordings hold up to 30 minutes. From the main menu, open **Replays** to save the recent drive or the last completed race. Select a saved recording to play or delete it. During playback, Space pauses, Left and Right seek five seconds, and Escape returns to the manager. On a wheel, use the accelerator, paddles and brake for the same controls.

A total loss cuts to a roadside view of the impact. In VR you can look around from that viewpoint. Saved footage plays locally and leaves your live race and driver statistics intact.

## Total losses

Shallow water slows the car and deep immersion floods the engine. A flooded car recovers automatically after 3.5 seconds, or you can recover immediately. On dry ground, landing damage depends on how fast the chassis closes on the slope. A hard cliff landing can total the car.

A hard impact can total the player car or a traffic vehicle. Several smaller hits can also exhaust the chassis, even after a panel reaches its final deformation stage. A light traffic check can still send a rival spinning with enough momentum to cause a pileup.

A collision that totals the chassis produces a fireball, sparks, flying bodywork and trailing smoke. The scorched wreck keeps its momentum. The blast can push nearby vehicles and cargo or finish off another damaged car. Each destroyed traffic car earns a one-time 300-point bonus multiplied by the current crash chain.

When **CAR TOTALLED** appears, use **R**, Touch **Y**, or the wheel’s recover button to get moving again. In timed races recovery returns you to the last checkpoint and adds three seconds. The driver guide and workshop show remaining body integrity after damage.

![A stock Cinder totals oncoming traffic on Foundry Circuit](docs/total-loss.webp)

## Nitro

Circuit and rally regulations disable nitro. In other events and free drive, hold **Shift**, Touch **B**, or the wheel’s boost button while accelerating in a forward gear. Nitro adds 60% engine torque, so the extra power still goes through the selected drivetrain and tire contact patches. Earn charge from near misses, approaching oncoming traffic, drifts, airtime, takedowns and wheelspin. Parking does not refill the tank.

To chain a Burnout, start with a full tank and keep nitro held for one complete burn, about 4.2 seconds. Fill the second **CHAIN** gauge by earning 30% of a tank in stunts during that burn. A successful chain immediately awards another full tank and 100 burnout points per chain level, up to 800 per refill. An early release banks what you earned. A hard wall impact breaks the chain and costs 22% of a tank. These rules combine traffic-check rewards with full-tank chaining. [Burnout Revenge manual](https://db.hfsplay.fr/files/2020/06/02/Burnout_Revenge_2005_Electronic_Arts_US_p3T5A2S.pdf) · [Burnout Paradise Remastered manual, Speed boost](https://eaassets-a.akamaihd.net/eahelp/manuals/burnout-paradise-remastered-manual_switch_en-gb.pdf#page=17)

![A full nitro refill and two-car crash chain on Foundry Circuit](docs/nitro.png)

## Build

Clone with the pinned XR64 submodule for full-length MOP1 radio playback.

```sh
git clone --recurse-submodules https://github.com/jebot-git/forzageddon.git
cd forzageddon
```

**Quest 3.** On Linux, install Python 3, CMake 3.20+, Ninja, JDK 17+, the Android SDK, and an ARM64 Android NDK. The verified build used NDK 29.0.14206865, SDK platform 36, and Build Tools 36.1.0. Set `ANDROID_HOME` and `JAVA_HOME` to your SDK and JDK. The build downloads and verifies libopus and the Khronos Android OpenXR loader, packages the native activity, and signs the APK with your local Android debug key. Add `--release` to package a non-debuggable APK.

```sh
python3 tools/build_quest.py
adb install -r build-quest/forzageddon-quest3.apk
```

**Windows OpenXR.** From Linux, add the LLVM-MinGW UCRT toolchain’s `bin` directory to `PATH` and run `python3 tools/build_windows.py`. The build uses CMake, Ninja, Git and pinned dependencies. It produces `build/publish/forzageddon-windows-x86_64.zip`.

**Linux OpenXR and desktop.** Install a C++20 compiler, CMake, Ninja, pkg-config, libopus development files, SDL2 development files (2.0.14+ for the virtual-wheel test), OpenGL, EGL, GLX, X11, and the OpenXR loader development package and OpenXR headers with `XR_EXT_hand_tracking_data_source` (the release build used 1.1.65 headers). A running OpenXR runtime supplies the headset. The default executable tries OpenXR and falls back to a desktop window. Use `--vr` to require a headset, or `--desktop` to launch the chase camera directly.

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

The [map physics audit](docs/map-physics-audit.md) records the full-region collision and surface checks, measured braking distances and elevated obstacle tests. The [TORCS comparison](docs/torcs-evaluation.md) includes measured tire and differential behavior, the [chassis comparison](docs/chassis-comparison.md) measures steering, suspension and aero against TORCS and OpenRally, and the [terrain tools comparison](docs/terrain-evaluation.md) covers GDAL and MARTINI on the shipped Welsh elevations.

The automated tests cover regional radio playback, road connectivity, terrain seams, swept chassis contact, shallow and deep river crossings, cliff landings, settlement populations, mirror optics, event entry and results, streaming, driving and career saves. The cockpit was also tested with both eyes of a simulated OpenXR headset at 1120 × 1120 per eye. In the Welsh rally evaluation, the stock car finished all seven stages using steering and pedals. It crossed 257 gates on 39.73 km of competition roads. A separate 1.03 km rendering sweep held 25 resident chunks and installed at most one detail mesh per frame during continuous travel. The region map and a rainy stage were tested in simulated OpenXR at 1120 × 1120 per eye. Frame timing on a physical Quest 3 remains unmeasured.

The player car bodies use CC0 meshes from the supplied OpenGameArt list. Both pedestrian meshes use pixiv’s CC0 VRoid hair samples. The authoring notes document sources, licenses, and the conversion to animated MD3. Gameplay and builds use the baked files in `assets/`. [Car sources and authoring](docs/model-references.md) · [Pedestrian sources and authoring](docs/pedestrian-models.md)

Rally starts with a spoken introduction and route-specific British English turn and distance calls. In the cockpit, the co-driver sits in the passenger seat wearing an open-face rally helmet. [Co-driver model](assets/licenses/rally_dog.md) · [Pace-note voice](assets/licenses/rally_voice.md)

The dashboard uses meshes derived from Barlow Condensed, distributed under the [SIL Open Font License](assets/type/OFL.txt). Implementation notes identify the specific original games, repositories, and behaviors used as references. [Driving references](docs/driving-references.md) · [Crash and pedestrian references](docs/mayhem-references.md) · [XR64 engine](https://github.com/jebot-git/xr-engine)
