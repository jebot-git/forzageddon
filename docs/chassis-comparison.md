# Steering, axle coupling and downforce in TORCS and OpenRally

**Preserve the turning radius requested by the existing steering rack when giving the front wheels different angles.** In an isolated Cinder R4 trial, this changed steady turning radii by less than 2% at all three tested speeds. TORCS demonstrates the geometry, OpenRally demonstrates speed-dependent control and separate countersteer assistance, and both provide an independent reference for anti-roll bar direction and magnitude.

The TORCS probes executed unmodified functions from the 1.3.10 release. The OpenRally probe executed TypeScript from commit `b5b2443b69fe61abdcfb01a50820dd7ab12a25fc`, using the project’s Three.js version and recording the wheel commands and body impulses passed to Rapier. It did not integrate a Rapier car. The Forzageddon experiment integrated the production car from `90d0616e0a819bf1907469c1492350921a32abe5` and a temporary copy with a single steering change. The probes run without graphics. [TORCS archive and licensing](torcs-evaluation.md) · [OpenRally production callers](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/hooks/useVehiclePhysics.ts#L383-L500) · [Forzageddon baseline](https://github.com/jebot-git/forzageddon/blob/90d0616e0a819bf1907469c1492350921a32abe5/src/driving.cpp)

## Steering through a hairpin

TORCS slews the commanded angle, assigns it to the outer wheel and derives the inner wheel angle from the wheelbase and track so both point around the same turn center. On the Cinder’s baseline 2.64 m wheelbase and 1.56 m track, a **30° outer-wheel command** produced **30.000° outer, 41.229° inner**, with an ideal 3.793 m radius at the rear axle midpoint. A **30° center-wheel command** instead calls for **26.253° outer, 34.841° inner**, preserving a 4.573 m radius. These are geometric, no-slip radii. TORCS's outer-wheel convention matters when porting a rack whose input previously turned both wheels equally. [TORCS steer.cpp](https://torcs.sourceforge.net/api/steer_8cpp_source.html) · [Chassis probe](../tools/torcs-evaluation/chassis_probe.cpp)

OpenRally’s default Stage 1 configuration made the following full-input commands with zero chassis slip. Its tire routine assigned the same value to both steerable wheels. It also offers extra countersteer authority when the car slides and can blend a partial driver input toward the direction of travel. Forzageddon can use different input curves for a wheel and thumbstick while computing a common physical left/right pair downstream. An assist that changes a real wheel driver’s commanded angle would need explicit tuning alongside force feedback. [OpenRally tire steering and assistance](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/tires.ts#L140-L172) · [Controller output](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/tires.ts#L384-L400) · [Default steering curve](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/config/vehicle.ts#L89-L97)

| Speed, km/h | 0 | 30 | 60 | 90 | 140 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Measured OpenRally angle on each front wheel | 34.615° | 22.500° | 14.063° | 9.730° | 6.429° |

The Forzageddon A/B trial drove the stock car from rest on flat dry asphalt. The same speed controller ran for 15 seconds at 120 Hz, turning after 5 seconds and collecting the final 5 seconds. Radius is horizontal distance divided by integrated yaw in radians. A center-preserving geometry change slightly widened the two slower runs and retained the fast corner radius. This is a more direct handling check than the geometric radius alone because it includes tire slip and weight transfer. [Turning probe](../tools/torcs-evaluation/turn_probe.cpp)

| Speed target / steering input | Mean speed, baseline → candidate | Measured radius, baseline → candidate |
| --- | ---: | ---: |
| 30 km/h / 0.65 | 29.859 → 29.886 km/h | 9.457 → 9.620 m |
| 60 km/h / 0.30 | 59.429 → 59.443 km/h | 27.752 → 28.187 m |
| 80 km/h / 0.30 | 78.936 → 78.942 km/h | 44.590 → 44.560 m |

## Integrated tire model and axle differential

The same trial was repeated with the integrated center-preserving steering, progressive lateral tire curve and selectable axle differential. The default stage limited-slip differential (LSD) gave the Cinder a 9.603 m circle in the slow turn. With almost identical road speeds, the 60 and 80 km/h turns widened by 7.9% and 9.1% compared with the steering-only candidate. Setting the integrated differential to open narrowed them by 0.741 m and 0.980 m respectively. The tire update and axle coupling both influence the result. [Production solver](../src/driving.cpp) · [Headless driving probe](../tools/torcs-evaluation/turn_probe.cpp)

| Speed target / steer | Baseline radius | Geometry only | Integrated, open | Integrated, stage LSD | Integrated, tight LSD | Stage mean speed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 30 km/h / 0.65 | 9.457 m | 9.620 m | 9.555 m | 9.603 m | 9.638 m | 29.992 km/h |
| 60 km/h / 0.30 | 27.752 m | 28.187 m | 29.669 m | 30.410 m | 30.888 m | 59.619 km/h |
| 80 km/h / 0.30 | 44.590 m | 44.560 m | 47.637 m | 48.617 m | 48.617 m | 79.225 km/h |

### Handbrake slide recovery

The car accelerated from rest to 60 km/h on each surface. It turned right with 0.45 steering input for 0.35 s, then applied the handbrake with 0.72 steering for 0.40 s. After handbrake release, both drivers held 25% throttle. One centered the wheel. The other countersteered using body sideslip and yaw rate, limited to 75% steering input. Peak slip is the largest absolute angle between the chassis and its horizontal travel after release. Recovery time measures when sideslip first stayed within 5° and yaw rate within 0.20 rad/s for a full 0.25 s.

| Surface and solver | Speed at release | Peak slip, centered / countersteered | Recovery, centered / countersteered |
| --- | ---: | ---: | ---: |
| Asphalt, baseline | 50.99 km/h | 54.22° / 50.40° | 1.650 / 1.683 s |
| Asphalt, geometry only | 51.03 km/h | 55.80° / 51.70° | 1.650 / 1.708 s |
| Asphalt, integrated stage LSD | 52.06 km/h | 37.36° / 31.06° | 1.658 / 1.317 s |
| Gravel, baseline | 54.40 km/h | 43.41° / 37.30° | 2.525 / 2.192 s |
| Gravel, geometry only | 54.41 km/h | 44.38° / 37.36° | 2.542 / 2.200 s |
| Gravel, integrated stage LSD | 55.04 km/h | 30.93° / 25.40° | 2.058 / 1.467 s |

The integrated car still broke rear traction on both surfaces. Countersteering shortened recovery by 0.341 s on asphalt and 0.591 s on gravel compared with centering the wheel on the same setup. The earlier solver reached a larger slip angle before release on the same driver inputs. Across solver versions these numbers therefore include both initiation and recovery behavior. With the integrated open differential, countersteered peak slip rose to 40.49° on asphalt and 38.13° on gravel.

The integrated source tested here had Git blob ID `ce0c879902d8e0075c3cc3aa1499f3dd50ec1d6d` for `src/driving.cpp`. Build the same probe against current `src/driving.cpp` and `src/roster.cpp`, with `-Isrc -Iengine/include`. Its optional argument selects `stage`, `open` or `tight`. Running without arguments selects the stock stage setup and also works on the earlier baseline.

## Anti-roll bars on uneven ground

TORCS’s axle routine transfers a spring force from one side to the other, proportional to suspension travel difference. Its optional third spring acts on average travel through a different term. OpenRally applies an impulse at each wheel mount, scales stiffness by chassis mass, adds roll-rate damping and skips a fully airborne axle. The earlier Forzageddon baseline sprang each wheel independently and damped chassis roll. The integrated model now transfers load between the two grounded tires before evaluating their available grip. [TORCS axle.cpp](https://torcs.sourceforge.net/api/axle_8cpp_source.html) · [OpenRally suspension.ts](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/suspension.ts#L186-L258)

With 0.28 m left and 0.32 m right spring length, zero roll rate and matched 4,200 N/m effective stiffness, both modules produced **+168 N on the left and −168 N on the right**. Equal lengths produced zero force in both. OpenRally used a 1,200 kg test body, its configured stiffness of 14 and mass scale of 0.25. Adding +0.3 rad/s roll rate reversed its response to **−336/+336 N**. Both wheels airborne yielded zero in OpenRally. This gives test cases for the force sign, zero net heave, damping and airborne handling. A wheel that leaves the ground should have zero tire traction even if the body and suspension still exchange impulses. [OpenRally tuning](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/config/physicsBalance.ts#L379-L389) · [OpenRally probe](../tools/torcs-evaluation/openrally_probe.ts)

### Anti-roll bars in Forzageddon

Each bar transfers vertical load from the wheel with less spring compression to its partner. The axle retains its total spring force. Transfer is limited by the unloading tire’s support and the receiving spring’s bump limit. If either wheel lacks compressive support, the bar on that axle disengages. The spring package remains independently adjustable. Rates below apply to a 1,200 kg vehicle. The solver scales them by fitted mass, including the 160 kg Raid addition. [Vehicle solver](../src/driving.cpp) · [Regression tests](../tests/driving.cpp)

| Stage setup | Front / rear rate | Test surface | Peak body roll, baseline → stage bars | Yaw rate 0.25 s after steer, baseline → stage bars | Straight 100 km/h braking distance, all bar choices |
| --- | ---: | --- | ---: | ---: | ---: |
| Tarmac | 6.3 / 4.8 kN/m | Asphalt | 4.499° → 3.200° | 29.638 → 29.520°/s | 31.763 m |
| Gravel | 4.2 / 3.6 kN/m | Gravel | 5.218° → 3.747° | 24.965 → 24.886°/s | 39.108 m |
| Raid | 2.4 / 2.1 kN/m | Gravel | 6.989° → 5.373° | 24.336 → 24.287°/s | 40.746 m |

The stock Cinder approached 60 km/h under a speed controller for five seconds, then turned right with 0.30 steering for three seconds. Stage bars reduced peak roll by 23–29% across the setups. Initial yaw response changed by less than 0.12°/s. A separate stop on each surface gave the same distance at baseline and for all three bar choices. On split asphalt/gravel, each choice still yawed toward the asphalt under braking. In the static gravel fixture, a 40 mm left-front rise added 168 N at the left front and removed 168 N at the right front, matching the reference above. Across all 11,664 mapped 70 km/h braking runs with the three bar balances, every car slowed below 0.5 m/s within 7.192 s, and the longest stop covered 67.534 m. [Extended braking matrix](../tests/surface_physics.cpp)

| Tarmac tune | Front outside minus inside load | Rear outside minus inside load | Final mean yaw rate |
| --- | ---: | ---: | ---: |
| Earlier independent springs | 3,400 N | 3,400 N | 31.202°/s |
| Stage Balance | 3,515 N | 3,256 N | 31.070°/s |
| Front Stiff | 3,785 N | 2,920 N | 30.766°/s |
| Rear Stiff | 3,246 N | 3,591 N | 31.381°/s |

The front-stiff car carried 56.5% of its final lateral load difference at the front axle. The rear-stiff car carried 47.5% there and turned slightly faster for the same steering input. These values describe a steady, moderate turn in the Cinder. They are simulation measurements. The baseline was commit `6c6132ddc19d9504aa093d591815621f3a06144d`. Rebuild the [anti-roll probe](../tools/torcs-evaluation/antiroll_probe.cpp) against each checkout’s `src/driving.cpp` and `src/roster.cpp` using `-std=c++20 -O2 -Isrc -Iengine/include`.

## Downforce at racing speeds

TORCS applies wing forces using squared airspeed, vertical velocity and wing incidence. OpenRally applies a stabilizing impulse along the car’s local downward axis that grows linearly with the magnitude of forward speed and caps at 70% of body weight. Its atmospheric drag calculation separately uses squared planar speed. The measured profiles below describe different components and calibrations. Their scaling matters more than their absolute difference. [TORCS aero.cpp](https://torcs.sourceforge.net/api/aero_8cpp_source.html) · [OpenRally aerodynamics.ts](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/aerodynamics.ts#L25-L87)

| Measured downward force | 20 m/s | 40 m/s | 80 m/s |
| --- | ---: | ---: | ---: |
| TORCS, one 0.5 m² wing, 10° incidence, level car | 170.87 N | 683.48 N | 2,733.92 N |
| OpenRally, default 150 kg chassis, factor 15 | 300.00 N | 600.00 N | 1,030.05 N |

For a wing-equipped Forzageddon prototype, front/rear load distribution and a configurable effective aero area would give the tune a measurable effect on fast corners. Tests should include drag-limited top speed and jump distance, since a global stability force also acts during flight. The baseline uses model-specific quadratic drag. No whole-car aero calibration or jump trial was performed here.

## Repeat the comparison

The upstream sources remain external to the runtime. OpenRally’s source license is MIT and requires retaining its notice with copies or substantial portions. TORCS’s tested source functions are GPLv2-or-later. These probes are isolated from the game build. [OpenRally license](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/LICENSE) · [TORCS licensing details](torcs-evaluation.md#reuse-and-licensing)

For the TORCS reference, use the compiler and header flags in the [original experiment](torcs-evaluation.md#reproduce-the-probes), substitute `tools/torcs-evaluation/chassis_probe.cpp` as the probe and link `steer.cpp`, `axle.cpp`, `susp.cpp`, and `aero.cpp` from simuv2.

For OpenRally, supply its pinned checkout and a temporary npm tools directory. Run from the Forzageddon repository root.

```bash
ref=$(mktemp -d)
git clone --filter=blob:none --sparse https://github.com/TensorDriftStudio/OpenRally "$ref/openrally"
git -C "$ref/openrally" sparse-checkout set src
git -C "$ref/openrally" checkout b5b2443b69fe61abdcfb01a50820dd7ab12a25fc
npm install --prefix "$ref/tools" --no-audit --no-fund esbuild@0.28.2 three@0.185.1
"$ref/tools/node_modules/.bin/esbuild" tools/torcs-evaluation/openrally_probe.ts \
    --bundle --platform=node --format=esm --alias:@="$ref/openrally/src" \
    --alias:three="$ref/tools/node_modules/three" --outfile="$ref/probe.mjs"
node "$ref/probe.mjs"
```

For the Forzageddon baseline, export `src` at commit `90d0616e0a819bf1907469c1492350921a32abe5` into a temporary directory. Compile `turn_probe.cpp` with that directory’s `driving.cpp` and `roster.cpp`, adding `-std=c++20 -O2` and an include path to its `src`. For the candidate, replace only the local wheel contact angle in the exported `driving.cpp` as shown below. Here `x` is the signed lateral position of the wheel and `halfBase` is half the wheelbase.

```cpp
const float tangent = std::tan(car.steeringAngle);
const float steer = front ? std::atan2(2.f * halfBase * tangent, 2.f * halfBase - x * tangent) : 0.f;
```
