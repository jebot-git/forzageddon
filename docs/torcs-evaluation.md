# TORCS vehicle dynamics and Forzageddon

This report records the handling baseline before the TORCS-inspired changes. In a matched flat-road wheel test, TORCS developed 46% more lateral force at 3° slip and about 2% less at 25°. The game now ships a revised tire curve, Ackermann steering and selectable axle differentials. The current measurements cover turn-in, split-grip launches, corner radius and slide recovery. [Current handling](driving-references.md#cornering-and-split-grip-launches) · [Chassis comparison](chassis-comparison.md)

I inspected the official **TORCS 1.3.10** source archive, released October 1, 2026. Its SHA-256 was `a1d41035fe62a7e8db0191f13615e7ca68945449f8bf6a2161d17aff2ffe8a2b`. The Forzageddon baseline was `0df0b886122f3f6160eddec333423d458818df9f`. The measurements below used the two standalone probes in this repository. [TORCS release](https://torcs.sourceforge.net/download/) · [Exact source archive](https://sourceforge.net/projects/torcs/files/all-in-one/1.3.10/torcs-1.3.10.tar.bz2/download) · [Forzageddon baseline](https://github.com/jebot-git/forzageddon/tree/0df0b886122f3f6160eddec333423d458818df9f)

A follow-up compares steering, anti-roll bars and downforce in both TORCS and OpenRally, including a Forzageddon A/B driving trial. [Chassis comparison](chassis-comparison.md)

## What the simulations do

| Subsystem | TORCS 1.3.10 | Forzageddon baseline and implications |
| --- | --- | --- |
| Tire contact | `src/modules/simu/simuv2/wheel.cpp` combines longitudinal slip and slip angle into a nonlinear tire force. It accounts for load, camber and caster, blends materials across a tire-width boundary, and updates temperature, pressure and wear. | `src/driving.cpp` takes four independent height and material samples. It shares a grip limit between longitudinal and lateral forces, accounts for load and wet/snow conditions, and exposes pneumatic aligning moment. Lateral force reaches a plateau. A progressive shoulder and a narrow transition at asphalt/gravel edges could improve steering feel. [TORCS wheel](https://torcs.sourceforge.net/api/wheel_8cpp_source.html) · [Forzageddon driving](../src/driving.cpp) |
| Suspension and steering | `susp.cpp`, `axle.cpp` and `steer.cpp` provide different bump/rebound damping curves, anti-roll bars and unequal inner/outer steering angles. Axle positions and wheel geometry come from each car’s definition. | The roster varies mass, center of gravity and yaw inertia. Wheelbase and track remain 2.64 m and 1.56 m for every car, and both front wheels receive the same angle. Per-model geometry is a smaller change than a new suspension solver. Collision extents, contact points and mesh wheel locations should be checked together. [TORCS steering](https://torcs.sourceforge.net/api/steer_8cpp_source.html) · [TORCS suspension](https://torcs.sourceforge.net/api/susp_8cpp_source.html) · [Forzageddon roster](../src/roster.cpp) |
| Engine, gearbox and axles | `engine.cpp` loads a table of engine torque versus shaft speed. `transmission.cpp` and `differential.cpp` include clutch transfer and open, spool, limited-slip and viscous configurations. The 155-DTM definition fits limited-slip front and rear differentials and a viscous center. | Forzageddon scales an analytic torque curve to each engine, models shift cuts and rim inertia, and divides each driven axle’s torque equally between its tires. Grip still limits each tire independently. A torque-biasing axle would give fresh behavior on split-grip launches. Keep the existing AWD handbrake disconnect and standing burnout rules. [TORCS transmission](https://torcs.sourceforge.net/api/transmission_8cpp_source.html) · [TORCS differential](https://torcs.sourceforge.net/api/differential_8cpp_source.html) · [Current drivetrain](driving-references.md) |
| Aerodynamics and body contact | `aero.cpp` and `car.cpp` apply drag, body lift and wing forces. `collide.cpp` uses circuit-local barrier/ground queries and SOLID for car contact. | The game has quadratic drag scaled per model, wheel rays, terrain sweeps, water recovery and gameplay-specific crash impulses. An optional axle downforce term would particularly suit the Vector PX. A wholesale collision swap would also have to reproduce impacts with streamed scenery, traffic and destructible objects. [TORCS aero](https://torcs.sourceforge.net/api/aero_8cpp_source.html) · [TORCS collisions](https://torcs.sourceforge.net/api/collide_8cpp_source.html) · [Forzageddon collision gameplay](../src/mayhem.cpp) |
| World, opponents and timing | `src/libs/robottools/rttrack.cpp` and `src/interfaces/track.h` describe a car relative to ordered track segments. The `bt` robot uses opponent, pit and strategy state. `raceman.h` specifies a 2 ms physics step and 20 ms robot interval. | Open-world traffic can enter either end of a road, leave the road, cross intersections and drive under or over structures. To use a TORCS robot, a closed race would need an ordered corridor, stable track-relative coordinates and an adapter for opponents. Forzageddon’s driving substep is at most 1/120 s. A literal 500 Hz port would run about 4.17 times as many integration steps per simulated second, before considering cost per step. [TORCS architecture](https://torcs.sourceforge.net/api/architecture.html) · [TORCS timing](https://torcs.sourceforge.net/api/faq.html) · [Regional world](../src/region.cpp) |

## Headless handling measurements

The wheel rig held forward speed at 20 m/s, vertical load at 2,943 N, nominal friction at 1.24 and longitudinal slip at zero. Camber was zero. In Forzageddon the lightly settled Cinder R4 was sampled during its first neutral step with lateral velocity applied. In TORCS the probe called the release’s unmodified `SimWheelUpdateForce` with the 155-DTM force-curve shape, neutral skill multiplier, unit surface and grip factors, and fixed suspension preload. It held each angle for 500 two-millisecond steps to settle the release’s force filter. These comparisons isolate steady wheel force. Lap times and validation against real-car telemetry would require separate trials. [TORCS car parameters and source manifest](https://torcs.sourceforge.net/media/cars/manifest.json) · [Forzageddon probe](../tools/torcs-evaluation/forza_probe.cpp) · [TORCS probe](../tools/torcs-evaluation/torcs_probe.cpp)

| Slip angle | 1° | 3° | 5° | 8° | 10° | 15° | 25° |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Forzageddon lateral force / vertical load | 0.227 | 0.681 | 1.134 | 1.240 | 1.240 | 1.240 | 1.240 |
| TORCS lateral force / vertical load | 0.482 | 0.995 | 1.152 | 1.222 | 1.235 | 1.238 | 1.212 |

The Forzageddon straight-line trial started each stock automatic on level ground with the Tarmac setup, full throttle and no nitro. A fresh car at 100 km/h applied full service brakes until speed reached 0.5 m/s. Distances are measured along the straight. The launch surface, braking surface and weather were held constant per trial. Each executable produced identical output on two consecutive runs on this host.

| Forzageddon car | 0–100 km/h asphalt / gravel | 100 km/h stop asphalt / gravel | Mean braking deceleration asphalt / gravel |
| --- | ---: | ---: | ---: |
| Cinder R4, AWD | 3.750 / 4.925 s | 31.763 / 47.795 m | 1.238 / 0.823 g |
| Pika Sprint, FWD | 6.208 / 11.150 s | 31.298 / 51.790 m | 1.256 / 0.759 g |
| Solstice GT, RWD | 3.817 / 9.900 s | 28.462 / 57.663 m | 1.381 / 0.682 g |

These launch times include differences in power, gearing, weight and grip across the roster. They establish an arcade-handling baseline for future tuning. TORCS whole-car acceleration and stopping remain unmeasured.

The differential rig passed unequal input speeds of 60 and 50 rad/s, equal output inertias of 1.5 kg·m² and 400 Nm of drive torque to a single 2 ms step of `SimDifferentialUpdate`, with zero wheel resistance, braking or engine reaction. The free differential produced **60.2667 / 50.2667 rad/s**. The limited-slip result was **58.0058 / 52.5276 rad/s** with 800 Nm locking torque and 0.10 maximum slip. The spool produced **60.2667 / 60.2667 rad/s**. Its implementation takes the first input shaft as the common starting speed. A newly locking axle in Forzageddon should conserve angular momentum when two unequal-speed wheels couple. For this symmetric rig that would produce 55.2667 rad/s on each shaft after the incoming torque impulse. [TORCS differential source](https://torcs.sourceforge.net/api/differential_8cpp_source.html)

## Reuse and licensing

The release’s root `COPYING` contains GPLv2. The individual `wheel.cpp`, `susp.cpp`, `differential.cpp` and `engine.cpp` headers permit version 2 or later. Copying these implementations into the distributed game requires planning for GPL-compatible distribution of the combined work, preservation of notices and corresponding source under GPL §3. The inspected Forzageddon checkout and XR64 submodule lack a top-level code license granting such redistribution. The bundled collision library has another notice in `src/modules/simu/simuv2/SOLID-2.0/include/SOLID/solid.h`, GNU Library GPL v2 or later. Asset grants in this repository are separate. A standalone evaluation executable and an original implementation based on measured behavior avoid introducing a TORCS dependency into the game or APK. [Release archive and COPYING](https://sourceforge.net/projects/torcs/files/all-in-one/1.3.10/torcs-1.3.10.tar.bz2/download) · [GPLv2 text](https://spdx.org/licenses/GPL-2.0-only.html) · [Upstream license overview](https://torcs.sourceforge.net/licenses/)

Asset terms vary even within one car. `data/cars/models/155-DTM/155-DTM.xml` has a GPLv2-or-later header. Its sibling `readme.txt` credits the artists and places the model under the Free Art License. `data/tracks/road/e-track-4/readme.txt` grants the same license for that artwork. The release’s main `README` §3 flags `data/cars/models/kc-*` and `pw-*`. For example, `kc-2000gt/readme.txt` limits redistribution to unchanged, credited, free copies and forbids using the car to build another model. Keep the game’s existing MD3 fleet. Any selected TORCS artwork would need its own provenance, terms and conversion review. [Upstream provenance](https://torcs.sourceforge.net/licenses/) · [Track manifest](https://torcs.sourceforge.net/media/tracks/manifest.json) · [Current MD3 sources](model-references.md)

## Implementation order and cost

These estimates cover one developer familiar with the current solver, including regression tests. Physical wheel and headset profiling would add time.

1. **Tire curve and split-surface response, roughly 2–5 developer-days.** Start on one stock car, adjust initial slope and high-slip falloff separately, then compare braking, drift recovery and steering torque on dry asphalt, gravel and wet road. Check standing burnouts, rear lock and countersteer. Add a narrow edge blend only where the terrain sampler can identify both road and verge.
2. **Car geometry and limited-slip differentials, roughly 1–2 developer-weeks.** Author axle distances and tire radius against the 16 wheel meshes. Test circle radii, split-grip acceleration, single-wheel lift and angular momentum through lock/unlock. Feed the two front slip angles into the existing physical-wheel feedback.
3. **Full simuv2 integration, multi-week investigation before estimating production work.** It would need a track/terrain adapter, axis and units conversion, configuration loading, contact ownership, mass and damage mapping, and Linux and Android performance measurements. A 500 Hz timing target needs a real Quest measurement with normal world streaming and mirrors active. Replacing the render, audio or race-engine modules adds little to this experiment. [TORCS simulation interface](https://torcs.sourceforge.net/api/sim_8h_source.html)

## Reproduce the probes

From the repository root on Linux, this builds separate headless executables. The second command assumes a released source tree extracted to `/tmp/torcs-1.3.10` and PLIB 1.8.5 development headers on the compiler’s include path. The temporary symlink reproduces TORCS’s installed math-header directory structure. Neither probe opens a display, initializes XR or writes a game profile.

```bash
c++ -O2 -std=c++20 -Isrc tools/torcs-evaluation/forza_probe.cpp \
    src/driving.cpp src/roster.cpp -o /tmp/fz-dynamics-probe
/tmp/fz-dynamics-probe

torcs_src=/tmp/torcs-1.3.10/src
sim="$torcs_src/modules/simu/simuv2"
inc=$(mktemp -d)
ln -s "$torcs_src/libs/math" "$inc/tmath"
c++ -O2 -std=c++20 -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -I"$inc" -I"$torcs_src/interfaces" -I"$torcs_src/linux" -I"$torcs_src/libs/tgf" \
    -I"$torcs_src/libs/robottools" -I"$torcs_src/libs/portability" \
    -I"$sim" -I"$sim/SOLID-2.0/include" tools/torcs-evaluation/torcs_probe.cpp \
    "$sim"/{wheel,susp,categories,differential,engine}.cpp "$torcs_src/libs/robottools/rttrack.cpp" \
    -o /tmp/torcs-dynamics-probe
/tmp/torcs-dynamics-probe
```
