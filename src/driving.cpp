#include "driving.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>
#include <utility>

namespace fz {
namespace {
constexpr float gravity = 9.81f, tireRadius = .335f, halfTrack = .78f, halfBase = 1.32f;
constexpr std::array<float, 6> ratios{3.10f, 2.13f, 1.62f, 1.29f, 1.05f, .86f};
struct Setup {
    float mass, sag, bumpTravel, damping, finalDrive;
    std::array<float, 3> friction; // Asphalt, gravel, grass.
};
constexpr Setup tarmac{1200, .105f, .115f, .68f, 4.35f, {1.24f,.77f,.56f}};
constexpr Setup gravel{1200, .145f, .175f, .62f, 4.60f, {1.08f,.96f,.66f}};
constexpr Setup raid  {1360, .200f, .235f, .66f, 4.85f, { .96f,.92f,.77f}};
const Setup& setupFor(RallySetup setup) {
    if (setup == RallySetup::Gravel) return gravel;
    return setup == RallySetup::Raid ? raid : tarmac;
}
float approach(float value, float target, float delta) {
    return value + std::clamp(target - value, -delta, delta);
}
struct Patch { float height; Surface surface; };

float engineForce(Car& car, const Setup& setup, float speed, float gas, bool boost, bool frontDrive, float dt) {
    const float axleRpm = std::abs(speed) * (60.f / (2.f * std::numbers::pi_v<float> * tireRadius)) * setup.finalDrive;
    car.shiftTime = std::max(0.f, car.shiftTime - dt);
    if (!car.airborne && car.shiftTime == 0.f) {
        const float rpm = axleRpm * ratios[car.gear-1];
        int next = car.gear;
        if (rpm > 6400 && next < 6) ++next;
        else if (rpm < 3200 && next > 1) --next;
        if (next != car.gear) { car.gear = next; car.shiftTime = .12f; }
    }
    float rimSpeed = 0.f;
    const size_t drivenWheels = frontDrive ? 2 : car.wheels.size();
    for (size_t i=0; i<drivenWheels; ++i) rimSpeed += std::abs(car.wheels[i].rimSpeed) / drivenWheels;
    const float transmission = ratios[car.gear-1] * setup.finalDrive;
    const float coupled = rimSpeed * transmission * 9.5493f / tireRadius;
    const float engineRpm = std::clamp(std::max(980.f + 1800.f * gas, coupled), 980.f, 7050.f);
    car.rpm += (engineRpm - car.rpm) * (1.f - std::exp(-13.f * dt));
    const float torque = 401.f - 0.0000095f * (car.rpm-4500.f) * (car.rpm-4500.f);
    const float limiter = std::clamp((7150.f - coupled) / 550.f, 0.f, 1.f);
    const float damageScale = 1.f - .043f * car.damage.front;
    return torque * transmission * .90f / tireRadius * gas * limiter * damageScale
         * (boost ? 1.6f : 1.f) * (car.shiftTime > .045f ? .21f : 1.f);
}

template<class Sample>
void tick(Car& car, const Controls& input, const Sample& sample, float dt) {
    const Setup& setup = setupFor(car.setup);
    const float gas = std::clamp(input.throttle, 0.f, 1.f), brake = std::clamp(input.brake, 0.f, 1.f);
    const float sinYaw = std::sin(car.yaw), cosYaw = std::cos(car.yaw);
    const float forward = car.vx * sinYaw + car.vz * cosYaw;
    const float side = car.vx * cosYaw - car.vz * sinYaw;
    const float speed = std::hypot(forward, side);
    const float steerLimit = .58f / (1.f + .041f * speed);
    const float steerTarget = steerLimit * std::clamp(input.steer, -1.f, 1.f) * (1.f - .026f * car.damage.front);
    car.steeringAngle = approach(car.steeringAngle, steerTarget, 2.65f * dt);
    const bool burnout = input.handbrake && speed < 2.5f;
    const bool reversing = forward <= .25f && gas < .05f;
    const float power = engineForce(car, setup, forward, gas, input.boost, input.handbrake, dt);
    const float engine = reversing ? -brake * 6600.f * std::clamp((9.f + forward) / 2.f, 0.f, 1.f) : power;
    const float footBrake = reversing ? 0.f : brake * setup.mass * 17.f;
    const float quarter = setup.mass * .25f, staticLoad = quarter * gravity;
    const float spring = staticLoad / setup.sag;
    const float damper = 2.f * setup.damping * std::sqrt(quarter * spring);
    float upForce = 0, forwardForce = 0, sideForce = 0, yawTorque = 0, rollTorque = 0, pitchTorque = 0;
    float driveSlip = 0, touchdown = 0;
    float chassisFloor = -std::numeric_limits<float>::infinity(), floorSpeed = 0;
    for (size_t i = 0; i < car.wheels.size(); ++i) {
        auto& wheel = car.wheels[i];
        const bool front = i < 2, right = i % 2 != 0;
        const float x = right ? halfTrack : -halfTrack, z = front ? halfBase : -halfBase;
        const Patch patch = sample(car.x + cosYaw*x + sinYaw*z, car.z - sinYaw*x + cosYaw*z);
        // Force acts upward while the tire is within the spring's extension travel.
        const float bodyHeight = car.y + std::sin(car.pitch)*z + std::sin(car.roll)*x;
        const float protrusion = patch.height - bodyHeight;
        // A wheel casts downward from its mount. A tall deck approached from below
        // presents a wall to the collision system, outside this suspension ray.
        const float compress = protrusion > setup.bumpTravel + .48f ? 0.f : std::max(0.f, setup.sag + protrusion);
        const float surfaceRise = car.initialized ? std::clamp((patch.height-wheel.previousHeight)/dt, -18.f, 18.f) : 0.f;
        const float closing = surfaceRise - car.verticalSpeed - car.pitchRate*z - car.rollRate*x;
        wheel.previousHeight = patch.height;
        const float bump = std::max(0.f, compress - setup.sag - setup.bumpTravel);
        const float load = compress > 0.f ? std::clamp(spring*(compress + 3.2f*bump) + damper*closing, 0.f, 9.f*staticLoad) : 0.f;
        wheel.normalLoad = load;
        wheel.compression = compress;
        wheel.grounded = load > 1.f;
        if (wheel.grounded) {
            touchdown = std::max(touchdown, closing);
            // Beyond the spring stroke the bump stop bears the chassis. Remove inward
            // velocity on contact so deep landings dissipate energy before rebounding.
            const float floor = patch.height - (bodyHeight-car.y) - setup.bumpTravel - .04f;
            if (floor > chassisFloor) {
                chassisFloor = floor;
                floorSpeed = surfaceRise - car.pitchRate*z - car.rollRate*x;
            }
        }
        upForce += load; rollTorque += x*load; pitchTorque += z*load;

        const float steer = front ? car.steeringAngle : 0.f;
        const float sn = std::sin(steer), cs = std::cos(steer);
        const float patchForward = forward - car.yawRate*x, patchSide = side + car.yawRate*z;
        const float along = patchForward*cs + patchSide*sn, across = patchSide*cs - patchForward*sn;
        if (!car.initialized) wheel.rimSpeed = along;
        // Integrate rim angular inertia in linear units r*omega. The implicit longitudinal
        // slip solve remains stable at launch, where a slip-ratio denominator approaches zero.
        constexpr float inverseRimMass = tireRadius*tireRadius / 1.50f;
        // Opening the centre coupling under handbrake diverts engine torque to
        // the front pair while the rear calipers hold the car.
        const float driveShare = input.handbrake ? (front ? .5f : 0.f) : (front ? .235f : .265f);
        const float drive = engine*driveShare;
        const float brakeForce = footBrake * (front ? .29f : .21f) + ((!front && input.handbrake) ? 6000.f : 0.f);
        float freeRim = approach(wheel.rimSpeed + drive*inverseRimMass*dt, 0.f, brakeForce*inverseRimMass*dt);
        const float stiffness = 11.f * load / std::max(3.5f, std::abs(along));
        float tireLong = stiffness * (freeRim - along) / (1.f + stiffness*inverseRimMass*dt);
        const bool lockedRear = input.handbrake && !front;
        float tireSide = -load * (lockedRear ? 1.5f : 13.f) * std::atan2(across, std::max(3.5f, std::abs(along)));
        const float mu = setup.friction[static_cast<size_t>(patch.surface)];
        const float loadFactor = std::clamp(1.09f - .09f * load / staticLoad, .72f, 1.09f);
        const float grip = mu * load * loadFactor * (1.f - .022f * (right ? car.damage.right : car.damage.left));
        const float requested = std::hypot(tireLong, tireSide);
        const float scale = requested > grip && requested > 0.f ? grip/requested : 1.f;
        tireLong *= scale; tireSide *= scale;
        wheel.rimSpeed = std::clamp(freeRim - tireLong*inverseRimMass*dt, -82.f, 82.f);
        wheel.angle = std::remainder(wheel.angle + wheel.rimSpeed*dt/tireRadius, 2.f*std::numbers::pi_v<float>);
        const float spin = std::abs(wheel.rimSpeed - along) / std::max(4.f, std::abs(along));
        wheel.slip = wheel.grounded ? std::clamp(std::max(spin, std::abs(across)/std::max(3.f,std::abs(along))), 0.f, 1.f) : 0.f;
        if (wheel.grounded && gas > 0.f) driveSlip = std::max(driveSlip, std::clamp((spin-.14f)*2.f, 0.f, 1.f));
        // The stationary handbrake launch holds the body while the driven front tires spin.
        if (burnout) { tireLong = 0.f; tireSide = 0.f; }
        const float rolling = patch.surface == Surface::Asphalt ? .014f : (patch.surface == Surface::Gravel ? .043f : .091f);
        tireLong -= rolling * load * std::clamp(along, -1.f, 1.f);
        const float fwd = tireLong*cs - tireSide*sn, lateral = tireSide*cs + tireLong*sn;
        forwardForce += fwd; sideForce += lateral;
        yawTorque += z*lateral - x*fwd;
    }
    // Project the summed support along the terrain plane. Use only axles/sides whose
    // two tires have contact, so the drop beyond a jump lip cannot pull the car forward.
    const auto slope = [&](size_t a, size_t b, size_t c, size_t d, float span) {
        float sum = 0; int pairs = 0;
        for (auto pair : {std::pair{a,b}, std::pair{c,d}}) {
            const auto& hi = car.wheels[pair.first]; const auto& lo = car.wheels[pair.second];
            if (hi.grounded && lo.grounded) { sum += hi.previousHeight-lo.previousHeight; ++pairs; }
        }
        return pairs ? std::clamp(sum / (span*pairs), -.8f, .8f) : 0.f;
    };
    const float grade = slope(0,2,1,3,2.f*halfBase), camber = slope(1,0,3,2,2.f*halfTrack);
    constexpr float cgHeight = .49f;
    pitchTorque += cgHeight*forwardForce; rollTorque += cgHeight*sideForce;
    forwardForce -= upForce*grade; sideForce -= upForce*camber;
    car.landingSpeed = car.airborne && upForce > 4.f ? touchdown : 0.f;
    car.airborne = upForce <= 4.f;
    car.initialized = true;
    const float drag = .48f * speed;
    const float accelF = (forwardForce - drag*forward) / setup.mass;
    const float accelS = (sideForce - drag*side) / setup.mass;
    car.vx += (sinYaw*accelF + cosYaw*accelS)*dt;
    car.vz += (cosYaw*accelF - sinYaw*accelS)*dt;
    if (burnout && !car.airborne) { car.vx = approach(car.vx,0.f,4.f*dt); car.vz = approach(car.vz,0.f,4.f*dt); }
    car.x += car.vx*dt; car.z += car.vz*dt;
    car.verticalSpeed += (upForce/setup.mass - gravity)*dt;
    car.y += car.verticalSpeed*dt;
    if (car.y < chassisFloor) {
        car.y = chassisFloor;
        car.verticalSpeed = std::max(car.verticalSpeed, std::min(floorSpeed, 0.f));
    }
    car.yawRate = (car.yawRate + yawTorque/(setup.mass*1.82f)*dt) / (1.f + .36f*dt);
    car.yaw = std::remainder(car.yaw + car.yawRate*dt, 2.f*std::numbers::pi_v<float>);
    car.pitchRate = std::clamp((car.pitchRate + pitchTorque/(setup.mass*1.58f)*dt) / (1.f+1.6f*dt), -2.f,2.f);
    car.rollRate = std::clamp((car.rollRate + rollTorque/(setup.mass*.74f)*dt) / (1.f+1.8f*dt), -2.f,2.f);
    car.pitch = std::clamp(car.pitch + car.pitchRate*dt,-.83f,.83f);
    car.roll = std::clamp(car.roll + car.rollRate*dt,-.8f,.8f);
    const float targetSpin = burnout && !car.airborne ? gas : driveSlip;
    car.wheelspin += (targetSpin - car.wheelspin) * (1.f-std::exp(-8.f*dt));
}

// Physics callers normally use 120 Hz. Bound each spring step for slower fixed clocks.
template<class Sample>
void advance(Car& car, const Controls& controls, const Sample& sample, float dt) {
    if (dt <= 0.f || !std::isfinite(dt)) return;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::min(dt, .25f)*120.f)));
    const float step = std::min(dt,.25f)/steps;
    float landing = 0.f;
    for (int i=0; i<steps; ++i) { tick(car, controls, sample, step); landing = std::max(landing,car.landingSpeed); }
    car.landingSpeed = landing;
}
}

float vehicleMass(RallySetup setup) { return setupFor(setup).mass; }

void drive(Car& car, const Controls& controls, HeightSampler height, SurfaceSampler surface, float dt) {
    advance(car, controls, [&](float x,float z) { return Patch{height(x,z),surface(x,z)}; }, dt);
}

void drive(Car& car, const Controls& controls, Surface uniform, float height, float dt) {
    // Reconstruct a local incline when older callers supply only the centre sample.
    const float speed = std::hypot(car.vx,car.vz);
    const float slope = speed > .5f && car.lastTravel > .004f ? std::clamp((height-car.previousHeight)/car.lastTravel,-.7f,.7f) : 0.f;
    const float x0=car.x, z0=car.z, dx=car.vx/std::max(speed,.5f), dz=car.vz/std::max(speed,.5f);
    advance(car, controls, [&](float x,float z) { return Patch{height+slope*((x-x0)*dx+(z-z0)*dz),uniform}; }, dt);
    car.previousHeight=height; car.lastTravel=std::hypot(car.x-x0,car.z-z0);
}
} // namespace fz
