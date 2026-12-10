# Driving references

Trigger Rally resolves the velocity of each wheel against the ground, limits available friction, and applies separate service and secondary brakes. Forzageddon approximates the four contact patches with front and rear axles. Steering changes front slip, and the handbrake reduces rear lateral grip. The force, steering and damping constants are original tuning for this map. [Trigger Rally vehicle simulation](https://github.com/winstonhong/Trigger-Rally/blob/1870df8fe9894822fabcc3af887ab99ef9f63070/src/psim/vehicle.cpp#L877-L988)

The 4x4 Evolution Build 57 reconstruction distinguishes held keys from one-shot input. The prototype samples throttle, brake, steering and handbrake as held controls each simulation tick, so a held input continues to act between display frames. [4x4e keyboard controller](https://github.com/americusmaximus/4x4e/blob/90c32ed6d9d30adaa7a7715a4dbe0bc71c1be580/Source/TRX/Input.KeyController.cxx#L47-L63)

The simulation uses metres, seconds, and radians. Asphalt, gravel and grass have distinct traction and rolling resistance. Uphill and downhill speed changes use the terrain height along the car’s path. Chassis pitch and roll feed the model transform. A standing burnout requires simultaneous throttle and handbrake, and releasing the handbrake lets the car launch.
