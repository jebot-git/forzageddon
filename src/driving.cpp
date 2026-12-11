#include "driving.hpp"
#include "static_contact.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>
#include <utility>

namespace fz {
namespace {
constexpr float gravity = 9.81f, drivelineRadius = .335f, halfTrack = .78f, halfBase = 1.32f;
struct TuneMenu { const char* name; std::array<const char*,3> values; };
constexpr std::array<TuneMenu,static_cast<size_t>(TuneItem::Count)> choices{{
    {"ENGINE", {"2.0 TURBO I4", "1.8 N/A I4", "3.2 V6"}},
    {"GEARBOX", {"RALLY 6-SPEED", "CLOSE 6-SPEED", "WIDE 6-SPEED"}},
    {"DRIVETRAIN", {"ALL-WHEEL DRIVE", "FRONT-WHEEL DRIVE", "REAR-WHEEL DRIVE"}},
    {"FINAL DRIVE", {"STANDARD", "SHORT +15%", "TALL -14%"}},
    {"TIRES", {"STAGE COMPOUND", "TARMAC SLICK", "LOOSE SURFACE"}},
    {"SUSPENSION", {"STAGE SPRINGS", "SOFT / LONG TRAVEL", "FIRM / SHORT TRAVEL"}},
    {"BRAKES", {"BALANCED 58:42", "FRONT BIAS 69:31", "REAR BIAS 49:51"}},
    {"STEERING", {"STANDARD RACK", "QUICK RACK", "TOURING RACK"}},
    {"SHIFT MODE", {"AUTOMATIC", "MANUAL", nullptr}},
    {"AXLE DIFF", {"STAGE LSD", "OPEN", "TIGHT LSD"}},
    {"ANTI-ROLL", {"STAGE BALANCE", "FRONT STIFF", "REAR STIFF"}}
}};
constexpr bool valid(TuneItem item) { return static_cast<size_t>(item)<choices.size(); }
int optionCount(TuneItem item) { return choices[static_cast<size_t>(item)].values[2] ? 3 : 2; }
struct EngineSpec { float peakTorque, peakRpm, curve, redline, launchRpm; };
constexpr std::array<EngineSpec,3> engines{{
    {401.f,4500.f,.0000095f,7050.f,2780.f},
    {274.f,5900.f,.0000052f,8050.f,3100.f},
    {465.f,3800.f,.0000105f,6500.f,2300.f}
}};
EngineSpec fittedEngine(const VehicleTune& tune,const CarSpec& spec) {
    const auto index=tuneIndex(tune,TuneItem::Engine);
    if(index!=0) return engines[index]; // The two crate motors have their own fixed output curves.
    EngineSpec engine=engines[0];
    // Scaling RPM stretches the torque curve horizontally. Scale torque inversely
    // to the RPM stretch as well, so its peak power follows the factory kW rating.
    const float revScale=spec.redlineRpm/engine.redline;
    const float torqueScale=(spec.powerKw/250.f)/revScale;
    engine.peakTorque*=torqueScale;
    engine.peakRpm*=revScale;
    engine.curve*=torqueScale/(revScale*revScale);
    engine.launchRpm*=revScale;
    engine.redline=spec.redlineRpm;
    return engine;
}
struct Gearbox { std::array<float,6> ratios; float reverse, shiftSeconds; };
constexpr std::array<Gearbox,3> gearboxes{{
    {{3.10f,2.13f,1.62f,1.29f,1.05f,.86f}, 3.26f,.12f},
    {{2.77f,2.20f,1.82f,1.54f,1.32f,1.15f}, 3.00f,.085f},
    {{3.62f,2.16f,1.50f,1.13f,.87f,.67f}, 3.72f,.16f}
}};
struct Setup {
    float mass, sag, bumpTravel, damping, finalDrive;
    std::array<float, 3> friction; // Asphalt, gravel, grass.
    std::array<float, 2> barRate; // N/m at the wheel, front and rear, for a 1,200 kg chassis.
};
constexpr Setup tarmac{1200, .105f, .115f, .68f, 4.35f, {1.24f,.77f,.56f}, {6300,4800}};
constexpr Setup gravel{1200, .145f, .175f, .62f, 4.60f, {1.08f,.96f,.66f}, {4200,3600}};
constexpr Setup raid  {1360, .200f, .235f, .66f, 4.85f, { .96f,.92f,.77f}, {2400,2100}};
const Setup& setupFor(RallySetup setup) {
    if (setup == RallySetup::Gravel) return gravel;
    return setup == RallySetup::Raid ? raid : tarmac;
}
Setup tunedChassis(const Car& car,const CarSpec& spec) {
    Setup setup=setupFor(car.setup);
    setup.mass=vehicleMass(car.setup,car.modelIndex);
    const int springs=tuneIndex(car.tune,TuneItem::Suspension), tires=tuneIndex(car.tune,TuneItem::Tires);
    constexpr float sag[]{1.f,1.28f,.78f}, travel[]{1.f,1.22f,.84f}, damp[]{1.f,.94f,1.11f};
    constexpr float mu[][3]{{1.f,1.f,1.f},{1.13f,.79f,.76f},{.88f,1.16f,1.21f}};
    constexpr float finalMultiplier[]{1.f,1.15f,.86f};
    setup.sag*=sag[springs]; setup.bumpTravel*=travel[springs]; setup.damping*=damp[springs];
    for(size_t i=0;i<setup.friction.size();++i) setup.friction[i]*=mu[tires][i]*(i==0?spec.asphaltGrip:spec.looseGrip);
    const int balance=tuneIndex(car.tune,TuneItem::AntiRoll);
    constexpr float frontRate[]{1.f,1.4f,.75f}, rearRate[]{1.f,.75f,1.4f};
    setup.barRate[0]*=setup.mass/1200.f*frontRate[balance];
    setup.barRate[1]*=setup.mass/1200.f*rearRate[balance];
    setup.finalDrive*=spec.finalDrive*finalMultiplier[tuneIndex(car.tune,TuneItem::FinalDrive)];
    return setup;
}
float approach(float value, float target, float delta) {
    return value + std::clamp(target - value, -delta, delta);
}
struct Patch { float height; Surface surface; };

struct ContactMaterial { float grip, rolling; };
ContactMaterial contactMaterial(Surface surface,float baseGrip,RoadCondition road,int tires,float speed) {
    struct Material { float wetGrip, snowGrip, dryRolling, wetRolling, snowRolling; };
    static constexpr Material materials[]{
        {.72f,.39f,.014f,.019f,.051f}, // Asphalt retains little mechanical grip beneath compacted snow.
        {.83f,.62f,.043f,.061f,.081f}, // Water and ruts add drag to unsealed roads.
        {.57f,.54f,.091f,.138f,.152f}  // Saturated turf is slippery and soft.
    };
    const auto& m=materials[static_cast<size_t>(surface)];
    const float wet=std::clamp(road.wetness,0.f,1.f), snow=std::clamp(road.snowCover,0.f,1.f);
    const float standingWater=surface==Surface::Asphalt ? .09f*std::clamp((speed-18.f)/26.f,0.f,1.f) : 0.f;
    float grip=std::lerp(1.f,m.wetGrip-standingWater,wet);
    grip=std::lerp(grip,m.snowGrip,snow);
    // Slicks lose adhesion sooner in water. The loose tire's tread clears slush.
    if(tires==1) grip*=1.f-.13f*std::max(wet,snow);
    if(tires==2) grip*=1.f+.12f*snow;
    const float rolling=std::lerp(std::lerp(m.dryRolling,m.wetRolling,wet),m.snowRolling,snow);
    return {baseGrip*grip,rolling};
}


// Keep direction changes gated to walking speed and reject damaging over-rev downshifts.
void selectGear(Car& car,const Controls& input,const Gearbox& box,const EngineSpec& engine,
                float shaftRpm,float forward,float speed,float dt) {
    car.shiftTime=std::max(0.f,car.shiftTime-dt);
    const bool up=input.shiftUp && !car.shiftUpHeld, down=input.shiftDown && !car.shiftDownHeld;
    car.shiftUpHeld=input.shiftUp; car.shiftDownHeld=input.shiftDown;
    int next=car.gear;
    if(isManual(car.tune) || input.selectedGear!=Controls::Sequential) {
        const bool direct=input.selectedGear!=Controls::Sequential;
        if(direct) next=std::clamp(input.selectedGear,-1,6);
        else if(up!=down) next=std::clamp(next+(up?1:-1),-1,6);
        const bool wrongDirection=(next==-1 && forward>1.f) ||
                                  (next>0 && (direct || car.gear<=0) && forward<-1.f);
        const bool overrev=next>0 && (direct ? next!=car.gear : next<car.gear) &&
                           shaftRpm*box.ratios[next-1]>engine.redline;
        if(wrongDirection || overrev) next=direct ? 0 : car.gear;
    } else if(car.gear<=0) {
        if(car.gear==0 || (input.throttle>.05f && speed<=.25f)) next=1;
    } else if(input.brake>.05f && input.throttle<.05f && speed<=.25f) {
        next=-1;
    } else if(!car.airborne && car.shiftTime==0.f) {
        const float rpm=shaftRpm*box.ratios[car.gear-1];
        if(rpm>engine.redline-650.f && next<6) ++next;
        else if(rpm<(engine.redline-650.f)*.5f && next>1) --next;
    }
    if(next!=car.gear) { car.gear=next; car.shiftTime=box.shiftSeconds; }
}

float engineForce(Car& car,const Setup& setup,const Gearbox& box,const EngineSpec& engine,
                  float gas,bool boost,float frontWeight,float dt) {
    float signedRim=0.f;
    for(size_t i=0;i<car.wheels.size();++i)
        signedRim+=car.wheels[i].rimSpeed*.5f*(i<2?frontWeight:1.f-frontWeight);
    const float ratio=car.gear<0 ? -box.reverse : (car.gear>0 ? box.ratios[car.gear-1] : 0.f);
    const float transmission=ratio*setup.finalDrive;
    const float coupled=std::abs(signedRim*transmission)*9.5493f/drivelineRadius;
    const float unloaded=car.gear==0 ? engine.redline : engine.launchRpm;
    const float rpm=std::clamp(std::max(980.f+(unloaded-980.f)*gas,coupled),980.f,engine.redline);
    car.rpm+=(rpm-car.rpm)*(1.f-std::exp(-13.f*dt));
    const float offPeak=car.rpm-engine.peakRpm;
    const float torque=std::max(0.f,engine.peakTorque-engine.curve*offPeak*offPeak);
    const float limiter=std::clamp((engine.redline+100.f-coupled)/550.f,0.f,1.f);
    const float damageScale=1.f-.043f*car.damage.front;
    const float power=torque*transmission*gas*limiter*damageScale*(boost?1.6f:1.f);
    // Closed-throttle pumping drag is reflected through the selected ratio. The
    // launch clutch opens near idle and neutral disconnects the engine entirely.
    const float overrun=std::clamp((coupled-1450.f)*.0042f,0.f,26.f)*(1.f-gas)*(1.f-gas);
    const float drag=std::copysign(overrun*std::abs(transmission),signedRim);
    return (power-drag)*.90f/drivelineRadius*(car.shiftTime>.045f?.21f:1.f);
}

struct Decks {
    HeightSampler base{};
    std::span<const WorldBox> roofs{};
    explicit operator bool() const { return base!=nullptr; }
    const WorldBox* roofAt(float x,float z) const {
        const WorldBox* best=nullptr;
        for(const auto& box:roofs)
            if(box.contains(x,z) && (!best || box.heightAt(x,z)>best->heightAt(x,z))) best=&box;
        return best;
    }
    float operator()(float x,float z) const {
        const float deck=base(x,z);
        const auto* roof=roofAt(x,z);
        return roof?std::max(deck,roof->heightAt(x,z)):deck;
    }
};

struct ChassisPose { float x,y,z,yaw,pitch,roll; };
struct Probe { float x,y,z; };
Probe probe(const ChassisPose& pose,float side,float fore,float clearance) {
    const float sn=std::sin(pose.yaw),cs=std::cos(pose.yaw);
    return {pose.x+cs*side+sn*fore,pose.y+std::sin(pose.pitch)*fore+std::sin(pose.roll)*side+clearance,
            pose.z-sn*side+cs*fore};
}

// Sweep the four wheel bump stops and the centre skid plate along the actual
// chassis motion. Vertical travel cannot skip the heightfield even when the
// body crosses the entire suspension travel in a single substep.
template<class Height>
void sweepTerrain(Car& car,const ChassisPose& start,float travel,const Height& solid,const Decks& deck) {
    const ChassisPose end{car.x,car.y,car.z,car.yaw,car.pitch,car.roll};
    float earliest=2.f,contactX=0,contactZ=0,lift=0;
    bool hitDeck=false;
    for (const auto offset:std::array<std::pair<float,float>,5>{{
            {-halfTrack,halfBase},{halfTrack,halfBase},{-halfTrack,-halfBase},{halfTrack,-halfBase},{0,0}}}) {
        const float allowance=offset.second==0.f?.19f:travel+.035f;
        const Probe a=probe(start,offset.first,offset.second,allowance),b=probe(end,offset.first,offset.second,allowance);
        const float dx=b.x-a.x,dz=b.z-a.z,dy=b.y-a.y;
        const int steps=std::max(1,int(std::ceil(std::hypot(dx,dz)/.4f)));
        const WorldBox* previousRoof=deck.roofAt(a.x,a.z);
        const bool onRoof=previousRoof && a.y>=previousRoof->heightAt(a.x,a.z)-.09f;
        float previous=0;
        for (int k=1;k<=steps;++k) {
            float t=float(k)/steps;
            const auto floor=[&](float f) {
                const float x=a.x+dx*f,z=a.z+dz*f;
                // Solid ground has no underside. A separate launch deck only
                // catches a descending wheel that was high enough to land on top.
                if (onRoof && previousRoof->contains(x,z))
                    return previousRoof->heightAt(x,z);
                if (deck && dy<0) {
                    const float top=deck(x,z);
                    if (a.y>=top-.005f) return top;
                }
                return solid(x,z);
            };
            const auto gap=[&](float f){return a.y+dy*f-floor(f);};
            const float distance=gap(t);
            if (distance<-.001f) {
                float lo=previous,hi=t;
                for (int n=0;n<8;++n) { float mid=(lo+hi)*.5f; if (gap(mid)>0) lo=mid; else hi=mid; }
                if (hi<earliest) {
                    earliest=hi;contactX=a.x+dx*hi;contactZ=a.z+dz*hi;
                    hitDeck=deck && floor(hi)>solid(contactX,contactZ)+.02f;
                }
                lift=std::max(lift,-gap(1.f));
                break;
            }
            previous=t;
        }
    }
    if (earliest>1.f) return;
    // Near a roof edge the normal comes from that same face. A sample just
    // outside the footprint belongs to the lower street, several metres down.
    const WorldBox* roof=hitDeck?deck.roofAt(contactX,contactZ):nullptr;
    const auto height=[&](float x,float z){return roof?roof->heightAt(x,z):(hitDeck?deck(x,z):solid(x,z));};
    constexpr float spacing=.14f;
    float nx=(height(contactX-spacing,contactZ)-height(contactX+spacing,contactZ))/(2*spacing);
    float nz=(height(contactX,contactZ-spacing)-height(contactX,contactZ+spacing))/(2*spacing);
    const float ny=1.f/std::sqrt(nx*nx+nz*nz+1.f);nx*=ny;nz*=ny;
    const float closing=-(nx*car.vx+ny*car.verticalSpeed+nz*car.vz);
    // A tall near-vertical bank is a side impact. Stop at first contact rather
    // than popping the car onto the top of the cliff.
    if (ny<.60f && nx*car.vx+nz*car.vz<-1.f) {
        const float t=std::max(0.f,earliest-.01f);
        car.x=std::lerp(start.x,end.x,t);car.z=std::lerp(start.z,end.z,t);
        car.y=std::lerp(start.y,end.y,t);
    } else {
        car.y+=lift;
    }
    if (closing>0.f) {
        car.vx+=nx*closing;car.vz+=nz*closing;car.verticalSpeed+=ny*closing;
        if (closing>car.terrainImpact.speed) car.terrainImpact={closing,nx,nz};
        car.landingSpeed=std::max(car.landingSpeed,closing);
    }
    car.airborne=false;
}

template<class Sample,class Height>
void tick(Car& car, const Controls& input, const Sample& sample,const Height& solid,const Decks& deck,float dt,RoadCondition road) {
    const ChassisPose start{car.x,car.y,car.z,car.yaw,car.pitch,car.roll};
    const bool wasAirborne=car.airborne;
    bool belowWheel=false;
    const auto& spec=carSpec(car.modelIndex);
    const Setup setup = tunedChassis(car,spec);
    const float gas = std::clamp(input.throttle, 0.f, 1.f), brake = std::clamp(input.brake, 0.f, 1.f);
    const float sinYaw = std::sin(car.yaw), cosYaw = std::cos(car.yaw);
    const float forward = car.vx * sinYaw + car.vz * cosYaw;
    const float side = car.vx * cosYaw - car.vz * sinYaw;
    const float speed = std::hypot(forward, side);
    const int rack=tuneIndex(car.tune,TuneItem::Steering);
    constexpr float lock[]{.58f,.67f,.49f}, rackRate[]{2.65f,3.8f,1.9f};
    const float steerLimit = lock[rack] / (1.f + .041f * speed);
    const float steerTarget = steerLimit * std::clamp(input.steer, -1.f, 1.f) * (1.f - .026f * car.damage.front);
    car.steeringAngle = approach(car.steeringAngle, steerTarget, rackRate[rack] * dt);
    const auto& box=gearboxes[tuneIndex(car.tune,TuneItem::Gearbox)];
    const auto motor=fittedEngine(car.tune,spec);
    selectGear(car,input,box,motor,std::abs(forward)*9.5493f/drivelineRadius*setup.finalDrive,forward,speed,dt);
    const bool autoReverse=!isManual(car.tune) && input.selectedGear==Controls::Sequential && car.gear==-1;
    const float accelerator=autoReverse ? (gas>.05f ? 0.f : brake) : gas;
    const float braking=autoReverse ? gas : brake;
    const float handbrake=std::max(float(input.handbrake),std::clamp(input.handbrakePressure,0.f,1.f));
    const bool standingHold=handbrake>.75f && speed<2.5f;
    const DriveLayout layout=driveLayout(car.tune,car.modelIndex);
    const bool rearBurnout=layout==DriveLayout::RWD && standingHold && accelerator>.05f && car.gear!=0;
    const float frontWeight=layout==DriveLayout::RWD ? 0.f : (layout==DriveLayout::FWD ? 1.f : std::lerp(.47f,1.f,handbrake));
    const auto frontAngles=frontSteeringAngles(car.steeringAngle);
    const float rpmWeight=frontWeight==.47f ? .5f : frontWeight;
    float engine=engineForce(car,setup,box,motor,accelerator,input.boost,rpmWeight,dt);
    if(car.gear==-1) engine=std::max(-6600.f,engine)*std::clamp((9.f+forward)/2.f,0.f,1.f);
    // A power-sensitive clutch transfers equal and opposite impulses within each
    // driven axle. Limit the impulse to equal rim speeds, even across a gear change.
    constexpr float inverseRimMass = drivelineRadius*drivelineRadius / 1.50f;
    constexpr float lockFraction[]{.20f,0.f,.34f};
    const float coupling=lockFraction[tuneIndex(car.tune,TuneItem::Differential)];
    for (size_t axle : {0u,2u}) {
        auto& left=car.wheels[axle].rimSpeed;
        auto& right=car.wheels[axle+1].rimSpeed;
        const float axleShare=axle==0 ? frontWeight : 1.f-frontWeight;
        const float limit=std::abs(engine)*axleShare*coupling*inverseRimMass*dt;
        const float transfer=std::clamp((left-right)*.5f,-limit,limit);
        left-=transfer;
        right+=transfer;
    }
    const int brakeTune=tuneIndex(car.tune,TuneItem::Brakes);
    constexpr float brakeBias[]{.58f,.69f,.49f}, brakePower[]{17.f,19.f,16.f};
    const int tires=tuneIndex(car.tune,TuneItem::Tires);
    const float treadRadius=tireRadius(tireSetupFor(car.setup,car.tune));
    const float footBrake = braking * setup.mass * brakePower[brakeTune];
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
        belowWheel|=protrusion>setup.bumpTravel+.48f;
        const float compress = protrusion > setup.bumpTravel + .48f ? 0.f : std::max(0.f, setup.sag + protrusion);
        const float surfaceRise = car.initialized ? std::clamp((patch.height-wheel.previousHeight)/dt, -18.f, 18.f) : 0.f;
        const float closing = surfaceRise - car.verticalSpeed - car.pitchRate*z - car.rollRate*x;
        wheel.previousHeight = patch.height;
        const float bump = std::max(0.f, compress - setup.sag - setup.bumpTravel);
        const float load = compress > 0.f ? std::clamp(spring*(compress + 3.2f*bump) + damper*closing, 0.f, 9.f*staticLoad) : 0.f;
        wheel.normalLoad = load;
        wheel.compression = compress;
        wheel.hubTravel = std::min(compress - setup.sag, setup.bumpTravel);
        wheel.surface = patch.surface;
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
    }

    // A twisted bar increases support at the compressed end and unloads its
    // partner. Conserve axle support and respect the per-wheel bump-stop limit.
    for (size_t axle=0;axle<setup.barRate.size();++axle) {
        auto& left=car.wheels[2*axle];
        auto& right=car.wheels[2*axle+1];
        if (!left.grounded || !right.grounded) continue;
        const float maxLoad=9.f*staticLoad;
        const float transfer=std::clamp(setup.barRate[axle]*(left.compression-right.compression),
            -std::min(left.normalLoad,maxLoad-right.normalLoad),
             std::min(right.normalLoad,maxLoad-left.normalLoad));
        left.normalLoad+=transfer;
        right.normalLoad-=transfer;
        left.grounded=left.normalLoad>1.f;
        right.grounded=right.normalLoad>1.f;
    }
    for (size_t i=0;i<car.wheels.size();++i) {
        auto& wheel=car.wheels[i];
        const bool front=i<2,right=i%2!=0;
        const float x=right?halfTrack:-halfTrack,z=front?halfBase:-halfBase;
        const float load=wheel.normalLoad;
        upForce += load; rollTorque += x*load; pitchTorque += z*load;

        const float steer = front ? frontAngles[i] : 0.f;
        const float sn = std::sin(steer), cs = std::cos(steer);
        const float patchForward = forward - car.yawRate*x, patchSide = side + car.yawRate*z;
        const float along = patchForward*cs + patchSide*sn, across = patchSide*cs - patchForward*sn;
        if (!car.initialized) wheel.rimSpeed = along;
        // Integrate rim angular inertia in linear units r*omega. The implicit longitudinal
        // slip solve remains stable at launch, where a slip-ratio denominator approaches zero.
        // A RWD standing burnout holds the front brakes. Sliding handbrake turns
        // lock the rear axle, and the AWD coupling routes engine torque forward.
        const float axleBrake=(rearBurnout ? front : !front) ? handbrake : 0.f;
        const float driveShare=.5f*(front ? frontWeight : 1.f-frontWeight);
        const float drive=engine*driveShare;
        const float brakeForce=footBrake*.5f*(front ? brakeBias[brakeTune] : 1.f-brakeBias[brakeTune])
                              +6000.f*axleBrake;
        float freeRim = approach(wheel.rimSpeed + drive*inverseRimMass*dt, 0.f, brakeForce*inverseRimMass*dt);
        const float stiffness = 11.f * load / std::max(3.5f, std::abs(along));
        float tireLong = stiffness * (freeRim - along) / (1.f + stiffness*inverseRimMass*dt);
        const auto material=contactMaterial(wheel.surface,setup.friction[static_cast<size_t>(wheel.surface)],road,tires,std::abs(along));
        wheel.gripCoefficient=material.grip;
        wheel.rollingResistance=material.rolling;
        const float loadFactor = std::clamp(1.09f - .09f * load / staticLoad, .72f, 1.09f);
        const float grip = material.grip * load * loadFactor * (1.f - .022f * (right ? car.damage.right : car.damage.left));
        const float slipAngle=std::atan2(across,std::max(3.5f,std::abs(along)));
        // A rounded cornering curve builds force near straight ahead, then sheds
        // a little grip after its peak. The rear handbrake softens its response.
        const float stiffnessAngle=.039f;
        const float lateralSlip=slipAngle*(front ? 1.f : std::lerp(1.f,.115f,axleBrake));
        const float slide=std::clamp((std::abs(slipAngle)-.19f)/.65f,0.f,1.f);
        const float slideGrip=1.f-.08f*slide*slide*(3.f-2.f*slide);
        float tireSide=-grip*slideGrip*lateralSlip/std::sqrt(stiffnessAngle*stiffnessAngle+lateralSlip*lateralSlip);
        const float requested = std::hypot(tireLong, tireSide);
        const float scale = requested > grip && requested > 0.f ? grip/requested : 1.f;
        tireLong *= scale; tireSide *= scale;
        wheel.lateralForce=standingHold ? 0.f : tireSide;
        // Pneumatic trail falls as the patch slides. Reverse changes which end trails.
        const float utilization=grip>0.f ? std::min(requested/grip,1.f) : 0.f;
        const float trail=.065f*(1.f-.82f*utilization*utilization)*std::clamp(along/3.f,-1.f,1.f);
        wheel.aligningMoment=-trail*wheel.lateralForce;
        wheel.rimSpeed = std::clamp(freeRim - tireLong*inverseRimMass*dt, -82.f, 82.f);
        wheel.angle = std::remainder(wheel.angle + wheel.rimSpeed*dt/treadRadius, 2.f*std::numbers::pi_v<float>);
        const float spin = std::abs(wheel.rimSpeed - along) / std::max(4.f, std::abs(along));
        wheel.slip = wheel.grounded ? std::clamp(std::max(spin, std::abs(across)/std::max(3.f,std::abs(along))), 0.f, 1.f) : 0.f;
        if (wheel.grounded && accelerator > 0.f && car.gear!=0 && driveShare>0.f) driveSlip = std::max(driveSlip, std::clamp((spin-.14f)*2.f, 0.f, 1.f));
        // The stationary launch holds the body while the driven tires spin.
        if (standingHold) { tireLong = 0.f; tireSide = 0.f; }
        tireLong -= material.rolling * load * std::clamp(along, -1.f, 1.f);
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
    const float cgHeight=spec.cgHeight;
    pitchTorque += cgHeight*forwardForce; rollTorque += cgHeight*sideForce;
    forwardForce -= upForce*grade; sideForce -= upForce*camber;
    car.landingSpeed = car.airborne && upForce > 4.f ? touchdown : 0.f;
    car.airborne = upForce <= 4.f;
    car.initialized = true;
    const float drag = .48f * spec.drag * speed;
    const float accelF = (forwardForce - drag*forward) / setup.mass;
    const float accelS = (sideForce - drag*side) / setup.mass;
    car.vx += (sinYaw*accelF + cosYaw*accelS)*dt;
    car.vz += (cosYaw*accelF - sinYaw*accelS)*dt;
    if (standingHold && !car.airborne) { car.vx = approach(car.vx,0.f,4.f*dt); car.vz = approach(car.vz,0.f,4.f*dt); }
    car.x += car.vx*dt; car.z += car.vz*dt;
    car.verticalSpeed += (upForce/setup.mass - gravity)*dt;
    car.y += car.verticalSpeed*dt;
    if (car.y < chassisFloor) {
        car.y = chassisFloor;
        car.verticalSpeed = std::max(car.verticalSpeed, std::min(floorSpeed, 0.f));
    }
    car.yawRate = (car.yawRate + yawTorque/(setup.mass*1.82f*spec.yawInertia)*dt) / (1.f + .36f*dt);
    car.yaw = std::remainder(car.yaw + car.yawRate*dt, 2.f*std::numbers::pi_v<float>);
    car.pitchRate = std::clamp((car.pitchRate + pitchTorque/(setup.mass*1.58f)*dt) / (1.f+1.6f*dt), -2.f,2.f);
    car.rollRate = std::clamp((car.rollRate + rollTorque/(setup.mass*.74f)*dt) / (1.f+1.8f*dt), -2.f,2.f);
    car.pitch = std::clamp(car.pitch + car.pitchRate*dt,-.83f,.83f);
    car.roll = std::clamp(car.roll + car.rollRate*dt,-.8f,.8f);
    if (wasAirborne || car.airborne || belowWheel || car.x!=start.x || car.z!=start.z || !deck.roofs.empty())
        sweepTerrain(car,start,setup.bumpTravel,solid,deck);
    car.wheelspin += (driveSlip - car.wheelspin) * (1.f-std::exp(-8.f*dt));
}

// Physics callers normally use 120 Hz. Bound each spring step for slower fixed clocks.
template<class Sample,class Height>
void advance(Car& car, const Controls& controls,const Sample& sample,const Height& solid,const Decks& deck,float dt,RoadCondition road) {
    car.terrainImpact={};
    if (dt <= 0.f || !std::isfinite(dt)) return;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::min(dt, .25f)*120.f)));
    const float step = std::min(dt,.25f)/steps;
    float landing = 0.f;
    for (int i=0; i<steps; ++i) { tick(car, controls, sample,solid,deck,step,road); landing = std::max(landing,car.landingSpeed); }
    car.landingSpeed = landing;
}
}

std::array<float,2> frontSteeringAngles(float centreAngle) {
    if (centreAngle==0.f) return {};
    // Both front wheel axes intersect the rear axle at the centre rack's turning radius.
    const float sn=std::sin(centreAngle),cs=std::cos(centreAngle);
    const float offset=halfTrack/(2.f*halfBase)*sn;
    return {std::atan2(sn,cs+offset),std::atan2(sn,cs-offset)};
}

const char* tuneName(TuneItem item) { return valid(item) ? choices[static_cast<size_t>(item)].name : ""; }
int tuneIndex(const VehicleTune& tune,TuneItem item) {
    return valid(item) ? std::min(int(tune.choices[static_cast<size_t>(item)]),optionCount(item)-1) : 0;
}
DriveLayout driveLayout(const VehicleTune& tune,int modelIndex) {
    // The factory option comes first. The next two positions always expose both
    // alternative conversions, including AWD on a normally two-wheel-drive car.
    const int offset=tuneIndex(tune,TuneItem::Drive);
    return static_cast<DriveLayout>((static_cast<int>(carSpec(modelIndex).defaultDrive)+offset)%3);
}
RallySetup tireSetupFor(RallySetup setup,const VehicleTune& tune) {
    const int tires=tuneIndex(tune,TuneItem::Tires);
    return tires==1?RallySetup::Tarmac:(tires==2&&setup!=RallySetup::Raid?RallySetup::Gravel:setup);
}
float tireRadius(RallySetup setup) {
    return setup==RallySetup::Raid?.448f:(setup==RallySetup::Gravel?.401f:.377f);
}
float engineRedlineRpm(const VehicleTune& tune,int modelIndex) {
    return fittedEngine(tune,carSpec(modelIndex)).redline;
}
float ratedPowerKw(const VehicleTune& tune,int modelIndex) {
    const int index=tuneIndex(tune,TuneItem::Engine);
    if(index==0) return carSpec(modelIndex).powerKw;
    const auto& engine=engines[index];
    // Peak of crank power for the parabolic torque curve, bounded by the rev limit.
    const float peak=engine.peakRpm;
    const float rpm=std::min(engine.redline,(2.f*peak+std::sqrt(peak*peak+3.f*engine.peakTorque/engine.curve))/3.f);
    const float offPeak=rpm-peak;
    const float torque=engine.peakTorque-engine.curve*offPeak*offPeak;
    return torque*rpm/9549.3f;
}
int engineCylinders(const VehicleTune& tune,int modelIndex) {
    const int engine=tuneIndex(tune,TuneItem::Engine);
    return engine==0 ? carSpec(modelIndex).cylinders : (engine==1 ? 4 : 6);
}
const char* tuneValue(const VehicleTune& tune,TuneItem item,int modelIndex) {
    if(item==TuneItem::Engine && tuneIndex(tune,item)==0) return carSpec(modelIndex).engineName;
    if(item==TuneItem::Drive) return choices[static_cast<size_t>(item)].values[static_cast<size_t>(driveLayout(tune,modelIndex))];
    return valid(item) ? choices[static_cast<size_t>(item)].values[tuneIndex(tune,item)] : "";
}
void setTuneIndex(VehicleTune& tune,TuneItem item,int index) {
    if(valid(item)) tune.choices[static_cast<size_t>(item)]=static_cast<std::uint8_t>(std::clamp(index,0,optionCount(item)-1));
}
void cycleTune(VehicleTune& tune,TuneItem item,int delta) {
    if(!valid(item)) return;
    const int count=optionCount(item);
    setTuneIndex(tune,item,(tuneIndex(tune,item)+count+delta%count)%count);
}
bool isManual(const VehicleTune& tune) { return tuneIndex(tune,TuneItem::Shifting)==1; }

float vehicleMass(RallySetup setup,int modelIndex) {
    return carSpec(modelIndex).massKg + (setupFor(setup).mass-tarmac.mass);
}

void drive(Car& car, const Controls& controls, HeightSampler height, SurfaceSampler surface, float dt, RoadCondition road,
           HeightSampler solidTerrain,std::span<const WorldBox> roofs) {
    const Decks decks{(!roofs.empty() || (solidTerrain && solidTerrain!=height))?height:nullptr,roofs};
    advance(car,controls,[&](float x,float z) {
        const auto* roof=decks.roofAt(x,z);
        const float base=height(x,z);
        if(roof) {
            const float top=roof->heightAt(x,z),dx=x-car.x,dz=z-car.z;
            const float sn=std::sin(car.yaw),cs=std::cos(car.yaw);
            const float mount=car.y+std::sin(car.pitch)*(sn*dx+cs*dz)+std::sin(car.roll)*(cs*dx-sn*dz);
            if(top>base && mount+.32f>=top) return Patch{top,Surface::Asphalt};
        }
        return Patch{base,surface(x,z)};
    },solidTerrain?solidTerrain:height,decks,dt,road);
}

void drive(Car& car, const Controls& controls, Surface uniform, float height, float dt, RoadCondition road) {
    // Reconstruct a local incline when older callers supply only the centre sample.
    const float speed = std::hypot(car.vx,car.vz);
    const float slope = speed > .5f && car.lastTravel > .004f ? std::clamp((height-car.previousHeight)/car.lastTravel,-.7f,.7f) : 0.f;
    const float x0=car.x, z0=car.z, dx=car.vx/std::max(speed,.5f), dz=car.vz/std::max(speed,.5f);
    const auto floor=[&](float x,float z){return height+slope*((x-x0)*dx+(z-z0)*dz);};
    advance(car,controls,[&](float x,float z){return Patch{floor(x,z),uniform};},floor,{},dt,road);
    car.previousHeight=height; car.lastTravel=std::hypot(car.x-x0,car.z-z0);
}
} // namespace fz
