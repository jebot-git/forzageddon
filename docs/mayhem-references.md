# Crash and pedestrian references

* The *Burnout Revenge* Xbox manual describes using traffic to cause a pileup and scoring the ensuing damage. In Forzageddon, a traffic check transfers momentum into a spinning wreck. A second collision can topple a crate or another vehicle and increase the crash multiplier. The three-second scoring window and impulse tuning are original to this prototype. [Original game manual, crash events](https://db.hfsplay.fr/files/2020/06/02/Burnout_Revenge_2005_Electronic_Arts_US_p3T5A2S.pdf#page=4)
* The `burnout-revenge` repository consulted was secretpray’s native Xbox 360 recompilation. Its Traffic Attack and crash-camera screenshots informed the immediate sparks, visible moving wrecks, and short scoring notices. [Project and screenshots at the consulted revision](https://github.com/secretpray/burnout-revenge/tree/0a6751f1ced138a2b2caaa6d51b4e1a891f1ff0d)
* Stainless Games describes the original *Carmageddon* as an open driving game with racing, opponent destruction, and pedestrian objectives. Forzageddon lets the player leave the rally line and earn separate kill and gore points in the same world. [Carmageddon Max Pack](https://store.steampowered.com/app/282010/Carmageddon_Max_Pack/)
* The requested PS3 port is spelled `dethracecarmaps3`. Its pedestrian module records a death transition once and updates short-lived gore effects separately. Forzageddon retires a struck actor once, then advances stylized particles that settle into temporary ground marks. Its own XR64 swept contacts and effects use the same fixed tick as driving. [Pedestrian module at the consulted revision](https://github.com/CarmaDan914/dethracecarmaps3/blob/54ca46fce38464b3e989093c07d44ac4651927cf/dethrace/src/DETHRACE/common/pedestrn.c#L660-L750)

## Cinder Vale encounters

The two north-facing ramps are left of the Foundry start grid and on the eastern industrial road. Their decks contribute to each wheel’s sampled road height. A high jump can clear a barrier or a car. Contact at the same elevation transfers linear and angular momentum into vehicles, breakable cargo, tire stacks and movable concrete barriers. Wrecks can hit walls or continue into another vehicle.

An impact can retire either pedestrian model and release six separately simulated pieces. Blood under a grounded tire feeds that tire’s own fading trail until it runs dry. Windshield splashes require a frontal hit and attach to the car so the driver can turn their head in VR. [Collision and effects tests](../tests/mayhem.cpp)


A witness who sees a pedestrian struck by the driver or by a moving wreck runs from the impact. Nearby witnesses can turn and run even when facing away. At greater distances the impact must be within their field of view, and buildings block sight at all distances. Witnesses choose diverging escape directions and avoid solid scenery before returning to a walk.

Ten boulevard lamps, three striped boards, the Cinder and Quarry wayfinding signs and the striped posts along the quarry stage have individual collision bodies. An ordinary impact bends the upper structure while its base stays attached. The normal component of impact speed and the striking body’s mass determine whether the mount shears. Detached posts slide, fall and present a low obstacle along their length. Their original sockets are passable after the fixture moves.

## Vehicle contact geometry

Each player car uses the horizontal convex outline and roof height of its stock MD3. Run `python3 tools/models/player_footprints.py` after changing those models. Each civilian uses its own tapered outline, including compression on damaged panels. The impact solver sweeps the two outlines and applies its impulse at the overlap of their bumper or flank contact surfaces. A centred hit transfers momentum forward. Striking one side of the bumper also imparts yaw. Loose traffic uses the same damaged outline against buildings and roadside objects.

The vehicle outlines represent stock bodywork at the current yaw. Roof heights bound vertical contact. Accessories, wheel steering, banking and local roof contours can alter a rendered silhouette. The regression test measures stock player geometry directly against the shipped MD3s and locates test trajectories from vertices of the parked, rotated civilian meshes. [Vehicle contact tests](../tests/traffic.cpp)
