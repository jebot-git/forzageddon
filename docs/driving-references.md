# Rally handling

Every car has four independently sampled contact patches, a 2.64 m wheelbase, a 1.56 m track and a configurable drivetrain. The Cinder R4 has all-wheel drive. Each model starts with its own factory drivetrain. Each simulation step measures the road height and material beneath each wheel. A damped spring and a progressive bump stop determine its normal load. Unequal loads pitch and roll the chassis. When every tire loses support over a crest, the car follows its launch velocity under gravity until it contacts the ground again.

Each tire has rotational inertia. Engine and brake torque change its rim speed. The difference between rim speed and road speed produces longitudinal force, and steering changes the angle between a front tire and its velocity. Each wheel shares a load-dependent friction limit between those two forces. This permits split-surface braking, power-on understeer and rear breakaway under handbrake. The front tires now follow separate Ackermann angles about the turning centre selected by the rack. Both the physics and the visible MD3 wheels use those angles. The gearbox cuts torque briefly during shifts. At a standstill, throttle plus handbrake holds the car for a burnout on the driven axle. Boost increases engine torque within the tire grip limit.

The following stage baselines describe the Cinder R4. Applying Raid adds 160 kg to the selected vehicle.

| Setup | Mass | Static suspension sag | Bump travel from rest | Final drive | Tire friction on asphalt / gravel / grass |
| --- | ---: | ---: | ---: | ---: | --- |
| Tarmac | 1,200 kg | 105 mm | 115 mm | 4.35 | 1.24 / 0.77 / 0.56 |
| Gravel | 1,200 kg | 145 mm | 175 mm | 4.60 | 1.08 / 0.96 / 0.66 |
| Raid | 1,360 kg | 200 mm | 235 mm | 4.85 | 0.96 / 0.92 / 0.77 |

## Powertrain and chassis tuning

The first engine option restores the selected model’s factory motor. Its torque curve is scaled to the car’s rated power and rev limit. The other two engine choices are crate motors and have the same specifications in every vehicle. The first drivetrain choice restores the factory axles. The next two choices convert the car to the remaining layouts. The garage fits each part independently of the stage setup. Final-drive and suspension changes scale the setup values in the table above. Tire compounds modify each surface coefficient. Each gearbox has six forward ratios and a reverse ratio.

| Engine | Peak torque | Torque peak | Rev limit |
| --- | ---: | ---: | ---: |
| Cinder R4 factory 2.0 turbo inline four | 401 Nm | 4,500 rpm | 7,050 rpm |
| 1.8 naturally aspirated inline four | 274 Nm | 5,900 rpm | 8,050 rpm |
| 3.2 V6 | 465 Nm | 3,800 rpm | 6,500 rpm |

| Gearbox | 1 | 2 | 3 | 4 | 5 | 6 | Reverse | Shift duration |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Rally | 3.10 | 2.13 | 1.62 | 1.29 | 1.05 | 0.86 | 3.26 | 120 ms |
| Close | 2.77 | 2.20 | 1.82 | 1.54 | 1.32 | 1.15 | 3.00 | 85 ms |
| Wide | 3.62 | 2.16 | 1.50 | 1.13 | 0.87 | 0.67 | 3.72 | 160 ms |

- **Axles.** AWD splits engine force 47% front and 53% rear. The handbrake opens the centre coupling and sends torque to the front axle. FWD powers only the front wheels. A stationary RWD burnout holds the front brakes and spins the rear tires. Moving handbrake turns lock the rear axle.
- **Axle differential.** Stage LSD is the default. Open is available immediately, and completing a rally unlocks Tight LSD. The clutch can transfer up to 20% (Stage) or 34% (Tight) of the axle’s absolute input torque between the wheels. Each transfer subtracts the same angular impulse from the faster shaft that it adds to the slower one. The clutch opens with zero input torque. Legacy garages retain their fitted parts and start with Stage LSD.
- **Final drive.** Short gears multiply the stage final drive by 1.15. Tall gears multiply it by 0.86. Short gearing raises the engine speed and wheel torque at the same road speed.
- **Brakes.** The balanced system sends 58% forward. The front-biased package sends 69% forward with stronger calipers. Rear bias sends 49% forward and allows earlier rear lockup.
- **Suspension and steering.** Soft springs add 28% static sag and 22% bump travel. Firm springs reduce sag by 22% and bump travel by 16%. A quick rack turns faster and reaches more lock. A touring rack slows inputs and limits lock.
- **Anti-roll bars.** Stage Balance sets the front/rear roll stiffness for each rally setup. Front Stiff multiplies front stiffness by 1.4 and rear by 0.75. Rear Stiff reverses those multipliers. With one wheel unsupported, that axle’s bar disengages. Select Front Stiff for a calmer steering response, or Rear Stiff for a quicker change of heading. The effect is modest and strongest in loaded corners. [Axle loads and handling measurements](chassis-comparison.md#anti-roll-bars-in-forzageddon)
- **Tires.** Stage tires follow the setup table. Tarmac slicks add 13% dry asphalt grip. Loose-surface tires add 16% gravel grip and 21% grass grip. Each specialized compound gives up grip away from its intended surface.

Automatic mode uses the brake pedal for reverse after the car slows. Throttle requests forward drive again after reversing. Automatic direction changes require total horizontal speed below 0.25 m/s, including sideways motion on a cambered or slippery road. In manual mode, each shift command selects one detent in the sequence R, N, 1 through 6. The throttle powers the selected gear, including reverse. The brake pedal always operates the service brakes in manual mode. Lifting off the throttle introduces engine braking through the selected gear. Neutral disconnects the engine and allows it to rev freely. The gearbox blocks direction changes while rolling against the selected gear above 1 m/s and rejects downshifts that would over-rev the engine. Nitro multiplies engine torque before gear reduction, so neutral, tire grip and the rev limiter still apply.

## Reference implementations

Trigger Rally’s vehicle loop resolves wheel velocity against the terrain, applies the wheel brakes and suspension forces, then limits the contact friction and feeds it back into wheel spin. Forzageddon uses an implicit longitudinal slip solve and an original torque curve and suspension calibration. [Trigger Rally wheel loop](https://github.com/winstonhong/Trigger-Rally/blob/1870df8fe9894822fabcc3af887ab99ef9f63070/src/psim/vehicle.cpp#L877-L988)

OpenRally uses front and rear suspension measurements when stabilizing roll and pitch. Its tire and drivetrain modules combine surface-dependent tire grip, speed-dependent steering lock, geared engine force, axle torque split and rear handbrake disconnection. These informed the choice to model load, steering and drive at individual contacts. [OpenRally suspension](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/suspension.ts#L19-L50) · [OpenRally tires](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/tires.ts#L118-L150) · [OpenRally drivetrain](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/drivetrain.ts#L128-L175)

The 4x4 Evolution Build 57 reconstruction distinguishes held controls from one-shot input. The prototype samples driving controls each tick and queues button presses for event navigation. [4x4e keyboard controller](https://github.com/americusmaximus/4x4e/blob/90c32ed6d9d30adaa7a7715a4dbe0bc71c1be580/Source/TRX/Input.KeyController.cxx#L47-L63)

## Measured behavior

At 120 Hz, on level asphalt with the undamaged Tarmac setup and boost off, the Cinder R4 reached 100 km/h from rest in 3.75 seconds. A full brake application from 100 km/h brought it below 0.5 m/s in 31.8 m. A 24 m/s approach to the 12 m test ramp with a 28% grade produced 1.54 seconds airborne and a 5.11 m apex above the landing surface. These figures describe the simulation. The parameters have not been calibrated against real-car telemetry. [Driving regression tests](../tests/driving.cpp)

### Cornering and split-grip launches

With the stock Cinder R4 at 20 m/s in neutral on flat asphalt, each front tire carried 2,943 N. The measured lateral force divided by wheel load was 0.507 at 1° of slip, 0.994 at 3°, 1.223 at 15° and 1.203 at 25°. The rounded response gives more force at turn-in and a gradual falloff in a slide. Longitudinal braking and cornering still share one grip limit. The earlier linear tire produced 0.681 at 3° and 1.240 at both 15° and 25°. The corresponding TORCS comparison at 3° measured 0.995. [Wheel comparison rig](torcs-evaluation.md)

A separate Cinder launch put the left wheels on saturated asphalt and the right wheels on saturated grass. After half a second at full throttle with the wheel straight, forward speed reached 1.97 m/s with an open differential, 2.63 m/s with Stage LSD and 2.64 m/s with Tight LSD. The front rim-speed difference fell from 32.92 m/s (open) to 3.62 m/s (stage) and 0.92 m/s (tight). Yaw also increased from 0.030 rad to 0.112 rad with the stage unit as the grippier side accelerated the car. These measurements include the starter car's AWD torque split. The regression exercises all three drive layouts and checks free-wheel angular momentum in forward and reverse. [Driving regressions](../tests/driving.cpp)

### Factory roster

Mass sets acceleration, spring loads and collision response. Each chassis also has its own tire coefficients, aerodynamic drag, final-drive ratio, yaw inertia and centre-of-gravity height. The last three columns use the same level asphalt, Tarmac setup, automatic gearbox and 120 Hz physics for every vehicle. Each acceleration run starts from rest on full throttle without nitro. The braking run starts at 100 km/h and ends below 0.5 m/s.

| Car | Factory drive | Mass (kg) | Engine (kW) | 0–100 km/h (s) | Speed after 120 s (km/h) | Braking (m) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Cinder R4 | AWD | 1200 | 250 | 3.75 | 226.8 | 31.8 |
| Vela S2 | AWD | 1245 | 264 | 3.61 | 239.3 | 30.6 |
| Larch Estate | AWD | 1490 | 181 | 5.49 | 205.4 | 33.9 |
| Meridian 1600 | RWD | 945 | 101 | 6.54 | 196.2 | 34.2 |
| Pika Sprint | FWD | 880 | 143 | 6.21 | 209.7 | 31.3 |
| Kestrel Tourer | FWD | 1670 | 128 | 9.37 | 183.6 | 36.7 |
| Union Interceptor | RWD | 1785 | 305 | 4.40 | 223.8 | 31.4 |
| Brass Eight | RWD | 1340 | 76 | 12.22 | 129.3 | 43.1 |
| Parcel Express | RWD | 2340 | 108 | 14.31 | 121.5 | 39.5 |
| Nomad 452 | AWD | 1920 | 114 | 10.76 | 141.5 | 37.4 |
| Tundra Scout | AWD | 1385 | 169 | 5.48 | 166.7 | 35.8 |
| Solstice GT | RWD | 1485 | 324 | 3.82 | 266.2 | 28.5 |
| Breakwater Ute | RWD | 1530 | 241 | 4.85 | 194.7 | 34.0 |
| Switchback RS | AWD | 1050 | 317 | 3.09 | 221.3 | 28.4 |
| Outrider Baja | AWD | 1700 | 290 | 4.46 | 195.7 | 34.4 |
| Vector PX | RWD | 955 | 371 | 3.38 | 285.4 | 26.9 |

### Weather and tire contact

The clock advances one solar hour per 40 seconds of driving. The sun changes direction throughout the day, with twilight near 06:00 and 18:00. Manual time selection blends to the next six-hour interval. Natural fronts cycle through rain, fog, clearing and snow. Manual weather selection requests the next condition and keeps it for two minutes before the natural sequence resumes. Visual rain, snow, fog and cloud amounts ease toward each new forecast over several seconds.

Rain accumulates on the road and drains after precipitation ends. Snow takes time to cover the ground, then melts into water, more quickly in rain and daylight. Fog alone changes visibility. Each contact samples the local road material and applies that material's response to water or snow. Saturated grass has higher rolling resistance and loses considerably more grip than wet gravel. Water reduces high-speed asphalt traction, and loose tread retains more snow grip than a tarmac slick.

These are level-ground Cinder R4 measurements at 120 Hz, on standard stage tires with the Tarmac setup, boost off. Braking starts at 100 km/h and ends below 0.5 m/s. Launch speed is measured three seconds after full throttle from rest.

| Tire contact | Dry braking (m) | Saturated braking (m) | Snow braking (m) | Dry / saturated / snow launch (km/h) |
| --- | ---: | ---: | ---: | --- |
| Asphalt | 31.8 | 43.4 | 71.6 | 86.5 / 73.0 / 42.7 |
| Gravel | 47.8 | 55.2 | 68.6 | 63.2 / 53.5 / 39.8 |
| Grass | 59.2 | 83.2 | 83.7 | 45.3 / 20.1 / 17.0 |

### Steering feedback and surface check

Front tire lateral force produces a self-aligning moment using a nominal 65 mm pneumatic trail. The model reduces that trail as the contact patch reaches its combined-grip limit and suppresses torque without ground contact. The Linux force-feedback path scales that moment for supported wheels. The vehicle model retains simplified torque curves, suspension and tire parameters.

The release test applies full braking to the starter car from 100 km/h on level ground and measures distance down to 0.5 m/s. These are simulation results.

| Surface | Dry | Wet | Snow |
| --- | ---: | ---: | ---: |
| Asphalt | 31.8 m | 43.4 m | 71.6 m |
| Gravel | 47.8 m | 55.2 m | 68.6 m |
| Grass | 59.2 m | 83.2 m | 83.7 m |
