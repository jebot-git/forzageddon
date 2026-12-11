// Bun or esbuild resolves these paths to the upstream checkout selected by the caller.
import { DEFAULT_VEHICLE_CONFIG as car } from '@/config/vehicle';
import { applyTireFrictionAndBrakes } from '@/utils/physics/tires';
import { applyAerodynamics } from '@/utils/physics/aerodynamics';
import { Vector3 } from 'three';
import { applyAntiRollBars } from '@/utils/physics/suspension';

const radiansToDegrees = 180 / Math.PI;
const step = 1 / 120;

for (const speed of [0, 30, 60, 90, 140]) {
    const frontAngles: number[] = [];
    const controller = {
        setWheelFrictionSlip() {},
        setWheelBrake() {},
        setWheelSteering(i: number, radians: number) { frontAngles[i] = radians * radiansToDegrees; },
    };
    applyTireFrictionAndBrakes(controller as Parameters<typeof applyTireFrictionAndBrakes>[0], car,
        { brake: 0, handbrake: false, steering: 1 }, speed, speed / 3.6, 0, 0, 0, 0);
    console.log(`${speed} km/h: front angles ${frontAngles.map(x => x.toFixed(3)).join(' / ')} deg`);
}

// Supply the previous suspension lengths and record the actual upstream body impulses.
// Both axles have the same left/right travel to avoid exciting the separate pitch controller.
for (const [left, right, rollRate, grounded] of [
    [.28, .28, 0, true], [.28, .32, 0, true], [.28, .32, .3, true], [.28, .32, 0, false],
] as const) {
    const forces = [0, 0];
    const zero = { x: 0, y: 0, z: 0 };
    const body = {
        mass: () => 1200, translation: () => zero, rotation: () => ({ ...zero, w: 1 }),
        angvel: () => ({ ...zero, z: rollRate }),
        applyTorqueImpulse() {},
        applyImpulseAtPoint(impulse: { y: number }, point: { x: number; z: number }) {
            if (point.z > 0) forces[point.x < 0 ? 0 : 1] += impulse.y / step;
        },
    };
    const controller = {
        wheelIsInContact: () => grounded,
        wheelSuspensionLength: (i: number) => i % 2 === 0 ? left : right,
        wheelChassisConnectionPointCs(i: number) {
            const [x, y, z] = car.wheels[i].position;
            return { x, y, z };
        },
    };
    applyAntiRollBars(body as Parameters<typeof applyAntiRollBars>[0],
        controller as Parameters<typeof applyAntiRollBars>[1], car, step);
    console.log(`travel ${left}/${right} m, roll ${rollRate}, grounded ${grounded}: front forces ${forces.map(x => x.toFixed(2)).join(' / ')} N`);
}

for (const speed of [20, 40, 80]) {
    let downforce = 0;
    const body = {
        mass: () => car.chassisMass,
        rotation: () => ({ x: 0, y: 0, z: 0, w: 1 }),
        applyImpulse(impulse: { y: number }) { downforce -= impulse.y / step; },
    };
    applyAerodynamics(body as Parameters<typeof applyAerodynamics>[0], car, speed, new Vector3(0, 0, speed), 10, step);
    console.log(`OpenRally default chassis at ${speed} m/s: ${downforce.toFixed(2)} N down`);
}
