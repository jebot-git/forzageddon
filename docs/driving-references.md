# Rally handling

Every car has four independently sampled contact patches, a 2.64 m wheelbase, a 1.56 m track and all-wheel drive. Each simulation step measures the road height and material beneath each wheel. A damped spring and a progressive bump stop determine its normal load. Unequal loads pitch and roll the chassis. When every tire loses support over a crest, the car follows its launch velocity under gravity until it contacts the ground again.

Each tire has rotational inertia. Engine and brake torque change its rim speed. The difference between rim speed and road speed produces longitudinal force, and steering changes the angle between a front tire and its velocity. Each wheel shares a load-dependent friction limit between those two forces. This permits split-surface braking, power-on understeer and rear breakaway under handbrake. The six-speed automatic has a short torque cut during shifts. At a standstill, throttle plus handbrake holds the car for a burnout. Boost increases engine torque within the tire grip limit.

| Setup | Mass | Static suspension sag | Bump travel from rest | Final drive | Tire friction on asphalt / gravel / grass |
| --- | ---: | ---: | ---: | ---: | --- |
| Tarmac | 1,200 kg | 105 mm | 115 mm | 4.35 | 1.24 / 0.77 / 0.56 |
| Gravel | 1,200 kg | 145 mm | 175 mm | 4.60 | 1.08 / 0.96 / 0.66 |
| Raid | 1,360 kg | 200 mm | 235 mm | 4.85 | 0.96 / 0.92 / 0.77 |

## Reference implementations

Trigger Rally’s vehicle loop resolves wheel velocity against the terrain, applies the wheel brakes and suspension forces, then limits the contact friction and feeds it back into wheel spin. Forzageddon uses an implicit longitudinal slip solve and an original torque curve and suspension calibration. [Trigger Rally wheel loop](https://github.com/winstonhong/Trigger-Rally/blob/1870df8fe9894822fabcc3af887ab99ef9f63070/src/psim/vehicle.cpp#L877-L988)

OpenRally uses front and rear suspension measurements when stabilizing roll and pitch. Its tire and drivetrain modules combine surface-dependent tire grip, speed-dependent steering lock, geared engine force, axle torque split and rear handbrake disconnection. These informed the choice to model load, steering and drive at individual contacts. [OpenRally suspension](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/suspension.ts#L19-L50) · [OpenRally tires](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/tires.ts#L118-L150) · [OpenRally drivetrain](https://github.com/TensorDriftStudio/OpenRally/blob/b5b2443b69fe61abdcfb01a50820dd7ab12a25fc/src/utils/physics/drivetrain.ts#L128-L175)

The 4x4 Evolution Build 57 reconstruction distinguishes held controls from one-shot input. The prototype samples driving controls each tick and queues button presses for event navigation. [4x4e keyboard controller](https://github.com/americusmaximus/4x4e/blob/90c32ed6d9d30adaa7a7715a4dbe0bc71c1be580/Source/TRX/Input.KeyController.cxx#L47-L63)

## Measured behavior

At 120 Hz, on level asphalt with the undamaged Tarmac setup and boost off, the car reached 100 km/h from rest in 3.74 seconds. A full brake application from 100 km/h brought it below 0.5 m/s in 31.8 m. A 24 m/s approach to the 12 m test ramp with a 28% grade produced 1.57 seconds airborne and a 5.19 m apex above the landing surface. These figures describe the simulation. The parameters have not been calibrated against real-car telemetry. [Driving regression tests](../tests/driving.cpp)
