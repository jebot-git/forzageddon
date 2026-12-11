#include "driving.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string_view>

namespace {
using namespace fz;
constexpr float tick = 1.f / 120.f;

void run(Car& car, Controls controls, int ticks, Surface surface = Surface::Asphalt, float grade = 0.f) {
    for (int i = 0; i < ticks; ++i) drive(car, controls, surface, car.z * grade, tick);
}

float level(float,float) { return 0.f; }
float jump(float,float z) { return z >= 0.f && z < 12.f ? z*.28f : 0.f; }
float cliffFace(float,float z) { return z<0.f ? 0.f : 14.f; }
float raisedDeck(float,float) { return 7.f; }
float narrowBank(float,float z) { return z>0.f && z<.55f ? 3.f : 0.f; }
float bank(float x,float) { return .16f*x; }
float ditch(float x,float z) { return x < 0.f && z > 0.f ? -2.f : 0.f; }
Surface tarmac(float,float) { return Surface::Asphalt; }
Surface loose(float,float) { return Surface::Gravel; }
Surface splitGrip(float x,float) { return x < 0.f ? Surface::Asphalt : Surface::Grass; }
void onTrack(Car& car, Controls controls, int ticks, HeightSampler height=level, SurfaceSampler surface=tarmac) {
    for (int i=0;i<ticks;++i) drive(car,controls,height,surface,tick);
}

float sideSlip(const Car& car) {
    return std::abs(car.vx * std::cos(car.yaw) - car.vz * std::sin(car.yaw));
}
}

int main() {
    int failures = 0;
    const auto check = [&](bool passed, const char* message) {
        if (!passed) { std::cerr << message << '\n'; ++failures; }
    };
    const Controls gas{.throttle = 1.f};
    for (float centre : {-.55f,-.2f,.2f,.55f}) {
        const auto angles=frontSteeringAngles(centre);
        const float radius=2.64f/std::tan(centre);
        check(std::abs(2.64f/std::tan(angles[0])-.78f-radius)<.001f &&
              std::abs(2.64f/std::tan(angles[1])+.78f-radius)<.001f,
              "both wheel axes meet at the rack's turning centre");
    }
    const auto straightAngles=frontSteeringAngles(0.f);
    check(straightAngles[0]==0.f && straightAngles[1]==0.f,"zero steering gives zero wheel angles");

    auto corneringForce=[](float degrees,RoadCondition weather) {
        Car car;
        onTrack(car,{},120);
        car.vz=20.f;
        car.vx=car.vz*std::tan(degrees*.017453293f);
        for (auto& wheel:car.wheels) wheel.rimSpeed=car.vz;
        drive(car,{.selectedGear=0},level,tarmac,tick,weather);
        return car.wheels[0].lateralForce/car.wheels[0].normalLoad;
    };
    const float turnIn=-corneringForce(3.f,{}), peak=-corneringForce(15.f,{}), slide=-corneringForce(25.f,{});
    check(turnIn>.95f && turnIn<1.04f && peak>1.20f && slide<peak-.01f && slide>peak*.95f,
          "neutral tire develops early cornering force and progressively loses grip beyond its peak");
    check(std::abs(corneringForce(-3.f,{})-turnIn)<.001f &&
          -corneringForce(3.f,{1.f,0.f})<turnIn*.75f,"lateral response mirrors across turns and follows wet grip");

    for (int layout=0;layout<3;++layout) {
        std::array<Car,3> launches;
        for (int diff=0;diff<3;++diff) {
            auto& car=launches[diff];
            setTuneIndex(car.tune,TuneItem::Drive,layout);
            setTuneIndex(car.tune,TuneItem::Differential,diff);
            for (int step=0;step<60;++step) drive(car,gas,level,splitGrip,tick,{1.f,0.f});
        }
        const int axle=layout==2?2:0;
        auto wheelDifference=[axle](const Car& c){return std::abs(c.wheels[axle].rimSpeed-c.wheels[axle+1].rimSpeed);};
        check(launches[0].vz>launches[1].vz+.15f && wheelDifference(launches[0])<wheelDifference(launches[1]) &&
              wheelDifference(launches[2])<wheelDifference(launches[0]),
              "power on split-grip asphalt and grass distinguishes open, stage and tight axle differentials");
    }
    Car lifted;
    setTuneIndex(lifted.tune,TuneItem::Drive,1);
    Car liftedOpen=lifted;
    setTuneIndex(liftedOpen.tune,TuneItem::Differential,1);
    onTrack(lifted,gas,29,ditch); onTrack(liftedOpen,gas,29,ditch);
    check(!lifted.wheels[0].grounded && lifted.wheels[1].grounded && lifted.vz>liftedOpen.vz+.25f,
          "stage differential can launch on the remaining grounded driven tire");
    for (float sign : {-1.f,1.f}) {
        Car stage{.y=9.f,.initialized=true,.gear=sign<0?-1:1};
        setTuneIndex(stage.tune,TuneItem::Drive,1);
        setTuneIndex(stage.tune,TuneItem::Shifting,1);
        for (size_t i=0;i<4;++i) stage.wheels[i].rimSpeed=sign*(i%2?1.f:3.f);
        Car open=stage;
        setTuneIndex(open.tune,TuneItem::Differential,1);
        onTrack(stage,gas,1); onTrack(open,gas,1);
        const float left=stage.wheels[0].rimSpeed-open.wheels[0].rimSpeed;
        const float right=stage.wheels[1].rimSpeed-open.wheels[1].rimSpeed;
        check(left*sign<-.01f && std::abs(left+right)<.0001f &&
              stage.wheels[2].rimSpeed==open.wheels[2].rimSpeed && stage.wheels[3].rimSpeed==open.wheels[3].rimSpeed,
              "airborne axle coupling conserves wheel momentum and leaves the undriven axle free in both directions");
    }

    Car asphalt, gravel, grass, boosted;
    run(asphalt, gas, 360);
    run(gravel, gas, 360, Surface::Gravel);
    run(grass, gas, 360, Surface::Grass);
    run(boosted, {.throttle = 1.f, .boost = true}, 360);
    check(asphalt.z > 30 && asphalt.x == 0.f && asphalt.vz > 20.f, "positive Z launch");
    check(asphalt.vz > gravel.vz && gravel.vz > grass.vz, "surface grip and resistance affect launch");
    check(boosted.vz > asphalt.vz + 1.f, "boost accelerates a moving car");

    std::array<float,carCount> launchSpeed{};
    for(int id=0;id<carCount;++id) {
        const auto& spec=carSpec(id);
        Car stock;
        stock.modelIndex=id;
        check(std::string_view(tuneValue(stock.tune,TuneItem::Engine,id))==spec.engineName
              && engineCylinders(stock.tune,id)==spec.cylinders, "factory engine label and cylinder count match fitted engine");
        check(driveLayout(stock.tune,id)==spec.defaultDrive, "factory driven axle matches model");
        check(ratedPowerKw(stock.tune,id)==spec.powerKw, "factory rating follows the selected model");
        setTuneIndex(stock.tune,TuneItem::Engine,1);
        check(std::lround(ratedPowerKw(stock.tune,id))==211 && engineCylinders(stock.tune,id)==4,
              "inline-four swap shows its actual rated power and cylinder count on every car");
        setTuneIndex(stock.tune,TuneItem::Engine,2);
        check(std::lround(ratedPowerKw(stock.tune,id))==264 && engineCylinders(stock.tune,id)==6,
              "V6 swap shows its actual rated power and cylinder count on every car");
        setTuneIndex(stock.tune,TuneItem::Engine,0);
        const auto first=driveLayout(stock.tune,id);
        cycleTune(stock.tune,TuneItem::Drive);
        const auto second=driveLayout(stock.tune,id);
        cycleTune(stock.tune,TuneItem::Drive);
        const auto third=driveLayout(stock.tune,id);
        check(first!=second && first!=third && second!=third, "each model can convert to both alternative layouts");
        cycleTune(stock.tune,TuneItem::Drive);
        onTrack(stock,{},1);
        float weight=0.f;
        for(const auto& wheel:stock.wheels) weight+=wheel.normalLoad;
        check(std::abs(weight/9.81f-spec.massKg)<.01f
              && vehicleMass(RallySetup::Raid,id)==spec.massKg+160.f, "suspension and stage configuration use model mass");
        onTrack(stock,gas,600);
        launchSpeed[id]=stock.vz;
        for(int j=0;j<id;++j) {
            check(std::string_view(carSpec(j).name)!=spec.name, "each roster entry has a distinct name");
            check(std::abs(launchSpeed[j]-stock.vz)>.02f, "each factory car delivers a distinct five-second launch");
        }
        check(stock.vz>15.f && stock.vz<42.f && !stock.airborne, "factory launch remains in road-speed range");
    }
    check(launchSpeed[13]>2.f*launchSpeed[8], "hillclimb hatch out-accelerates the delivery van");
    check(&carSpec(-1)==&carSpec(0) && &carSpec(carCount)==&carSpec(0), "invalid roster index resolves to starter car");
    for(int id : {4,15}) {
        Car car;
        car.modelIndex=id;
        onTrack(car,{.throttle=1.f,.handbrake=true},180);
        const int driven=id==4 ? 0 : 2;
        check(std::abs(car.wheels[driven].rimSpeed)>8.f && std::abs(car.wheels[2-driven].rimSpeed)<.01f,
              "factory front- and rear-wheel-drive burnouts spin their respective axles");
    }
    Car prototype{.vz=100.f/3.6f,.modelIndex=15}, tourer{.vz=100.f/3.6f,.modelIndex=7};
    for(auto car : {&prototype,&tourer}) {
        for(int i=0;i<1200 && car->vz>.5f;++i) onTrack(*car,{.brake=1.f},1);
    }
    check(prototype.z<29.f && tourer.z>40.f, "model tire grip changes actual stopping distance");

    for(Surface surface : {Surface::Asphalt,Surface::Gravel,Surface::Grass}) {
        std::array<float,3> distances{},launches{},coasts{};
        const std::array roads{RoadCondition{},RoadCondition{1.f,0.f},RoadCondition{0.f,1.f}};
        for(size_t j=0;j<roads.size();++j) {
            Car stopping{.vz=100.f/3.6f}, launch, coasting{.vz=20.f};
            for(int i=0;i<2000 && stopping.vz>.5f;++i)
                drive(stopping,{.brake=1.f},surface,0.f,tick,roads[j]);
            for(int i=0;i<360;++i) {
                drive(launch,gas,surface,0.f,tick,roads[j]);
                drive(coasting,{},surface,0.f,tick,roads[j]);
            }
            distances[j]=stopping.z; launches[j]=launch.vz; coasts[j]=coasting.vz;
            check(stopping.vz<=.5f,"vehicle stops on every weather and road combination");
        }
        const char* material=surface==Surface::Asphalt ? "Asphalt" : surface==Surface::Gravel ? "Gravel" : "Grass";
        std::cout<<material<<" 100 km/h braking to 0.5 m/s, dry/wet/snow (m): "
                 <<distances[0]<<" / "<<distances[1]<<" / "<<distances[2]<<'\n';
        check(distances[1]>distances[0]+5.f && distances[2]>distances[1],
              "wet and snowy surfaces extend emergency braking distance");
        check(launches[0]>launches[1]+1.f && launches[1]>launches[2]+.5f,
              "wet and snowy surfaces reduce launch traction");
        check(coasts[0]>coasts[1]+.1f && coasts[1]>coasts[2]+.2f,
              "standing water, mud and snow add rolling resistance");
    }
    Car split{.vz=20.f};
    drive(split,{.brake=1.f},level,splitGrip,tick,{1.f,.2f});
    check(split.wheels[0].surface==Surface::Asphalt && split.wheels[1].surface==Surface::Grass
          && split.wheels[0].gripCoefficient>split.wheels[1].gripCoefficient
          && split.wheels[1].rollingResistance>split.wheels[0].rollingResistance,
          "each wheel resolves its own material even under the same weather");
    Car tread,slickSnow;
    setTuneIndex(tread.tune,TuneItem::Tires,2); setTuneIndex(slickSnow.tune,TuneItem::Tires,1);
    drive(tread,{},Surface::Gravel,0.f,tick,{1.f,1.f});
    drive(slickSnow,{},Surface::Gravel,0.f,tick,{1.f,1.f});
    check(tread.wheels[0].gripCoefficient>1.7f*slickSnow.wheels[0].gripCoefficient,
          "loose tread retains more snow adhesion than a tarmac slick");

    Car turning = asphalt, sliding = asphalt;
    run(turning, {.steer = 1.f}, 75);
    run(sliding, {.steer = 1.f, .handbrake = true}, 75);
    check(turning.x > 0.5f && turning.yaw > 0.1f, "turn right while moving forward");
    check(sideSlip(sliding) > sideSlip(turning) + 1.f, "handbrake breaks rear traction");
    run(asphalt, {.brake = 1.f}, 120);
    check(asphalt.vz > 0.f && asphalt.vz < 12.f, "service brake sheds forward speed");
    run(asphalt, {.brake = 1.f}, 240);
    check(asphalt.vz < -1.f, "held brake engages reverse after stopping");
    run(asphalt, {.brake = 1.f, .steer = 1.f}, 60);
    check(asphalt.yaw < -0.05f, "steering yaw reverses when backing up");

    Car burnout;
    run(burnout, {.throttle = 1.f, .handbrake = true}, 120);
    check(burnout.wheelspin > 0.95f && burnout.z == 0.f, "handbrake holds car during a standing burnout");
    check(burnout.wheels[0].rimSpeed > 8.f && std::abs(burnout.wheels[2].rimSpeed) < .1f,
          "the standing burnout spins the driven front tires while the rear brakes hold");
    const auto before=burnout.wheelAngles();
    run(burnout, {.throttle=1.f,.handbrake=true}, 1);
    const auto after=burnout.wheelAngles();
    check(std::abs(after[0]-before[0])>.1f && std::abs(after[1]-before[1])>.1f
          && after[2]==before[2] && after[3]==before[3], "front wheel angles advance while rear wheels stay locked");
    run(burnout, gas, 120);
    check(burnout.z > 3.f, "releasing handbrake launches the car");
    run(burnout, {}, 120);
    check(burnout.wheelspin < .01f, "driven wheel speed returns to road speed off throttle");

    Car uphill{.vz = 12.f}, downhill = uphill;
    run(uphill, {}, 120, Surface::Gravel, 0.12f);
    run(downhill, {}, 120, Surface::Gravel, -0.12f);
    check(downhill.vz > uphill.vz + 1.5f, "grade accelerates and slows coasting vehicles");
    check(uphill.y > 0.8f && downhill.y < -0.8f, "chassis follows rolling terrain");
    check(uphill.pitch > 0.02f && downhill.pitch < -0.02f, "chassis pitches with the grade");
    Car parked;
    onTrack(parked, {}, 120);
    float load = 0.f;
    for (const auto& wheel : parked.wheels) {
        load += wheel.normalLoad;
        check(wheel.grounded && wheel.compression > .08f, "each spring supports the parked chassis");
    }
    check(std::abs(load - 1200.f*9.81f) < 10.f && std::abs(parked.y)<.001f, "static wheel loads balance vehicle weight");
    onTrack(parked, {}, 1, ditch);
    check(!parked.wheels[0].grounded && parked.wheels[1].grounded && !parked.airborne, "a ditch unloads a single tire");
    check(std::abs(parked.wheels[0].hubTravel+.105f)<.001f && std::abs(parked.wheels[1].hubTravel)<.001f,
          "unsupported corner extends, opposite hub stays at ride height");
    for(auto stage:{RallySetup::Tarmac,RallySetup::Gravel,RallySetup::Raid}) for(int tire=0;tire<3;++tire) {
        Car rolling{.vz=12.f,.setup=stage};
        setTuneIndex(rolling.tune,TuneItem::Tires,tire);
        onTrack(rolling,{},1);
        const float radius=tireRadius(tireSetupFor(stage,rolling.tune));
        for(auto& wheel:rolling.wheels) check(std::abs(wheel.angle*radius-wheel.rimSpeed*tick)<.00001f,
              "rendered tread covers the distance travelled at its fitted radius");
    }
    VehicleTune motor;
    for(int model=0;model<carCount;++model) {
        for(int swap=0;swap<3;++swap) {
            setTuneIndex(motor,TuneItem::Engine,swap);
            const float limiter=swap==0?carSpec(model).redlineRpm:(swap==1?8050.f:6500.f);
            check(engineRedlineRpm(motor,model)==limiter,"tachometer redline follows the installed engine");
        }
    }
    // A one-step fixture omits damper velocity so the difference at the opposite tire
    // measures bar torsion directly. Symmetric heave supplies the ordinary spring load.
    constexpr std::array<std::array<float,2>,3> stageBars{{{6300,4800},{4200,3600},{2400,2100}}};
    constexpr std::array<std::array<float,2>,3> barTuning{{{1,1},{1.4f,.75f},{.75f,1.4f}}};
    const auto leftRise = +[](float x,float) { return x < 0.f ? .04f : 0.f; };
    const auto rightRise = +[](float x,float) { return x > 0.f ? .04f : 0.f; };
    const auto uniformRise = +[](float,float) { return .04f; };
    for (auto setup : {RallySetup::Tarmac,RallySetup::Gravel,RallySetup::Raid}) {
        for (int model : {0,8}) for (int choice : {0,1,2}) {
            Car fixture;
            fixture.modelIndex=model;
            fixture.setup=setup;
            setTuneIndex(fixture.tune,TuneItem::AntiRoll,choice);
            const auto contacts=[&](HeightSampler patch) {
                Car car=fixture;
                onTrack(car,{},1,patch);
                return car.wheels;
            };
            const auto flat=contacts(level),heave=contacts(uniformRise);
            const auto left=contacts(leftRise),right=contacts(rightRise);
            const auto gap=contacts(+[](float x,float z) {
                if (z <= 0.f) return 0.f;
                return x < 0.f ? -2.f : .04f;
            });
            for (size_t axle=0;axle<2;++axle) {
                const size_t l=axle*2,r=l+1;
                const float expected=.04f * stageBars[static_cast<size_t>(setup)][axle] *
                                     barTuning[choice][axle] * vehicleMass(setup,model)/1200.f;
                check(std::abs(left[l].normalLoad-heave[l].normalLoad-expected)<.1f &&
                      std::abs(flat[r].normalLoad-left[r].normalLoad-expected)<.1f,
                      "one-wheel compression adds and removes equal anti-roll force at its two tires");
                check(std::abs(left[l].normalLoad-right[r].normalLoad)<.1f &&
                      std::abs(left[r].normalLoad-right[l].normalLoad)<.1f,
                      "reversing the road crossfall reverses anti-roll transfer");
            }
            check(!gap[0].grounded && gap[0].normalLoad==0.f &&
                  std::abs(gap[1].normalLoad-heave[1].normalLoad)<.1f,
                  "one wheel over an edge disengages that axle's bar");
        }
    }
    Car droop;
    setTuneIndex(droop.tune,TuneItem::AntiRoll,1);
    onTrack(droop,{},1,+[](float x,float z) { return z>0.f ? (x<0.f ? .10f : -.102f) : 0.f; });
    check(!droop.wheels[1].grounded && droop.wheels[1].normalLoad==0.f &&
          droop.wheels[0].normalLoad>5000.f,
          "a stiff bar can unload a tire near full droop without creating negative traction");

    std::array<Car,3> nearTurn{};
    std::array<float,3> brakingDistances{};
    for (int choice : {0,1,2}) {
        auto& turning=nearTurn[choice];
        turning.vz=60.f/3.6f;
        setTuneIndex(turning.tune,TuneItem::AntiRoll,choice);
        Car leftTurn=turning;
        onTrack(turning,{.throttle=.22f,.steer=.30f},120);
        onTrack(leftTurn,{.throttle=.22f,.steer=-.30f},120);
        check(std::abs(turning.wheels[0].normalLoad-leftTurn.wheels[1].normalLoad)<.1f &&
              std::abs(turning.wheels[2].normalLoad-leftTurn.wheels[3].normalLoad)<.1f,
              "left and right cornering mirror the outside axle loads");
        Car straight{.vz=100.f/3.6f};
        straight.tune=turning.tune;
        for (int i=0;i<1200 && straight.vz>.5f;++i) onTrack(straight,{.brake=1.f},1);
        brakingDistances[choice]=straight.z;
        Car splitBraking{.vz=20.f};
        splitBraking.tune=turning.tune;
        onTrack(splitBraking,{.brake=1.f},60,level,splitGrip);
        check(splitBraking.yaw<-.025f,"split-surface braking yaws toward the asphalt for each bar choice");
        Car flying{.vz=9.f,.y=4.f,.roll=.26f};
        flying.tune=turning.tune;
        onTrack(flying,{.steer=1.f},30);
        check(flying.airborne && std::all_of(flying.wheels.begin(),flying.wheels.end(),[](const auto& wheel) {
                  return !wheel.grounded && wheel.normalLoad==0.f && wheel.lateralForce==0.f;
              }),"a fully airborne car has zero support and tire force for each bar choice");
    }
    auto transferAt=[&](int tune,int left) {
        return nearTurn[tune].wheels[left].normalLoad-nearTurn[tune].wheels[left+1].normalLoad;
    };
    check(transferAt(1,0)>transferAt(0,0)+100.f && transferAt(0,0)>transferAt(2,0)+100.f &&
          transferAt(2,2)>transferAt(0,2)+100.f && transferAt(0,2)>transferAt(1,2)+100.f,
          "the stiff axle carries a greater share of load transfer in a right turn");
    check(nearTurn[1].yawRate<nearTurn[0].yawRate && nearTurn[0].yawRate<nearTurn[2].yawRate,
          "front-stiff setup turns more slowly than rear-stiff for the same steering input");
    check(std::abs(brakingDistances[0]-brakingDistances[1])<.001f &&
          std::abs(brakingDistances[0]-brakingDistances[2])<.001f,
          "bar tuning preserves symmetric straight-line stopping distance");
    Car banked;
    onTrack(banked, {}, 240, bank);
    check(banked.roll > .1f && banked.roll < .22f, "crossfall banks chassis through left and right suspension");

    Car transfer;
    onTrack(transfer,gas,240);
    check(transfer.wheels[2].normalLoad > transfer.wheels[0].normalLoad + 300.f, "acceleration loads rear axle");
    onTrack(transfer,{.brake=1.f},40);
    check(transfer.wheels[0].normalLoad > transfer.wheels[2].normalLoad + 800.f, "braking loads front axle");
    onTrack(transfer,{.steer=1.f},45);
    check(transfer.wheels[0].normalLoad > transfer.wheels[1].normalLoad + 500.f, "outside tires load in a right turn");
    Car damaged, intact; damaged.damage.front=damaged.damage.left=damaged.damage.right=3;
    onTrack(damaged,gas,360); onTrack(intact,gas,360);
    check(damaged.vz > 12.f && damaged.vz + .7f < intact.vz,
          "severe damage preserves mobility");

    Car straight;
    int sprint = 0;
    while (straight.vz < 100.f/3.6f && sprint < 1800) { onTrack(straight,gas,1); ++sprint; }
    check(sprint*tick > 3.f && sprint*tick < 7.f && straight.gear >= 2 && straight.rpm > 3000.f,
          "0-100 km/h sprint uses multiple gear ratios");
    onTrack(straight,gas,120*80);
    check(straight.vz > 50.f && straight.vz < 68.f && straight.gear == 6 && straight.rpm <= 7050.f,
          "top gear and rev limiter bound speed");
    Car braking{.vz=100.f/3.6f};
    for(int i=0; i<1200 && braking.vz>.5f; ++i) onTrack(braking,{.brake=1.f},1);
    check(braking.z > 27.f && braking.z < 45.f && braking.vz <= .5f, "100 km/h braking distance");
    Car mixed{.vz=20.f};
    onTrack(mixed,{.brake=1.f},120,level,splitGrip);
    check(mixed.yaw < -.1f, "split grip brakes yaw toward the higher traction side");
    Car dirtCar, hardCar;
    dirtCar.setup = RallySetup::Gravel;
    onTrack(dirtCar,gas,360,level,loose); onTrack(hardCar,gas,360,level,loose);
    check(dirtCar.vz > hardCar.vz + 1.f, "gravel setup improves loose-surface traction");
    Car raidCar; raidCar.setup = RallySetup::Raid; onTrack(raidCar,{},1);
    check(raidCar.wheels[0].compression > .18f && raidCar.wheels[0].normalLoad > 3200.f,
          "raid chassis has greater mass and droop travel");

    VehicleTune profile;
    for (int i=0; i<static_cast<int>(TuneItem::Count); ++i) {
        const auto item=static_cast<TuneItem>(i);
        cycleTune(profile,item,-1);
        check(tuneIndex(profile,item)>0 && *tuneName(item) && *tuneValue(profile,item), "garage cycles backward through named parts");
        cycleTune(profile,item,1);
        check(tuneIndex(profile,item)==0, "garage parts wrap to default");
    }
    Car stick; setTuneIndex(stick.tune,TuneItem::Shifting,1);
    onTrack(stick,{.shiftDown=true},30);
    check(stick.gear==0, "holding downshift enters neutral once");
    onTrack(stick,{.throttle=1.f,.boost=true},120);
    check(stick.gear==0 && stick.rpm>6000.f && std::abs(stick.vz)<.001f && stick.wheelspin<.01f,
          "neutral free revs with no boost or drive at the wheels");
    onTrack(stick,{.shiftDown=true},1); onTrack(stick,gas,140);
    check(stick.gear==-1 && stick.vz < -2.f, "manual reverse uses throttle");
    onTrack(stick,{.shiftUp=true},1); onTrack(stick,{},1); onTrack(stick,{.shiftUp=true},1);
    check(stick.gear==0, "reverse-to-forward interlock while rolling backward");
    onTrack(stick,{.brake=1.f},120); onTrack(stick,{.shiftUp=true},1); onTrack(stick,gas,1200);
    check(stick.gear==1 && stick.vz>14.f && stick.vz<22.f, "manual first stays on limiter until driver shifts");
    onTrack(stick,{.throttle=1.f,.shiftUp=true},180);
    check(stick.gear==2 && stick.vz>22.f, "manual upshift engages next ratio only once");
    onTrack(stick,{.shiftDown=true},1);
    check(stick.gear==2, "dangerous over-rev downshift is rejected");

    Car pattern;
    onTrack(pattern,{.throttle=1.f,.selectedGear=0},100);
    check(pattern.gear==0 && std::abs(pattern.vz)<.001f, "H-pattern neutral overrides automatic drive");
    onTrack(pattern,{.throttle=1.f,.selectedGear=-1},140);
    check(pattern.gear==-1 && pattern.vz<-2.f, "H-pattern reverse uses accelerator with stock automatic setting");
    onTrack(pattern,{.selectedGear=1},1);
    check(pattern.gear==0, "H-pattern forward gear cannot engage while rolling backward");
    Car overrev{.vz=34.f,.gear=4};
    onTrack(overrev,{.throttle=1.f,.selectedGear=1},1);
    check(overrev.gear==0, "H-pattern over-rev attempt leaves transmission uncoupled");
    Car align{.vz=18.f};
    onTrack(align,{.steer=.55f},8);
    check(align.wheels[0].lateralForce>0.f && align.wheels[0].aligningMoment<0.f,
          "loaded front tire generates a restoring moment in a right turn");
    Car suspended{.vz=18.f,.y=4.f};
    onTrack(suspended,{.steer=.55f},8);
    check(!suspended.wheels[0].grounded && suspended.wheels[0].aligningMoment==0.f,
          "airborne tire applies no restoring moment");
    Car unbraked{.vz=14.f}, analog=unbraked, locked=unbraked;
    onTrack(unbraked,{},20);
    onTrack(analog,{.handbrakePressure=.35f},20);
    onTrack(locked,{.handbrake=true},20);
    check(unbraked.wheels[2].rimSpeed>analog.wheels[2].rimSpeed &&
          analog.wheels[2].rimSpeed>locked.wheels[2].rimSpeed,"analog handbrake applies proportional rear brake");
    Car broadside{.vx=3.f};
    onTrack(broadside,{.brake=1.f},1);
    check(broadside.gear==1,"braking during a sideways slide cannot select automatic reverse");
    Car reverseSlide{.vx=3.f,.gear=-1};
    onTrack(reverseSlide,{.throttle=1.f},1);
    check(reverseSlide.gear==-1,"a sideways slide in reverse must settle before automatic forward drive");
    Car reverseAuto; onTrack(reverseAuto,{.brake=1.f},160);
    check(reverseAuto.gear==-1 && reverseAuto.vz<-2.f, "automatic reverse selects reverse gear");
    onTrack(reverseAuto,gas,300);
    check(reverseAuto.gear>=1 && reverseAuto.vz>2.f, "automatic brake-to-forward transition");
    Car weaker; setTuneIndex(weaker.tune,TuneItem::Engine,1); onTrack(weaker,gas,360);
    check(weaker.vz+2.f<intact.vz, "engine swap changes acceleration at full throttle");
    Car close{.vz=13.f}, wide=close;
    setTuneIndex(close.tune,TuneItem::Shifting,1); setTuneIndex(wide.tune,TuneItem::Shifting,1);
    close.gear=wide.gear=3;
    setTuneIndex(close.tune,TuneItem::Gearbox,1); setTuneIndex(wide.tune,TuneItem::Gearbox,2);
    onTrack(close,{.throttle=.5f},60); onTrack(wide,{.throttle=.5f},60);
    check(close.rpm>wide.rpm+500.f, "gearbox ratios change shaft speed in the same gear");
    Car engaged{.vz=15.f}, coasting=engaged;
    setTuneIndex(engaged.tune,TuneItem::Shifting,1); setTuneIndex(coasting.tune,TuneItem::Shifting,1);
    coasting.gear=0; onTrack(engaged,{},120); onTrack(coasting,{},120);
    check(engaged.vz+.25f<coasting.vz,"closed throttle in first produces more engine braking than neutral");
    Car shortDiff{.vz=14.f}, tallDiff=shortDiff;
    setTuneIndex(shortDiff.tune,TuneItem::Shifting,1); setTuneIndex(tallDiff.tune,TuneItem::Shifting,1);
    shortDiff.gear=tallDiff.gear=3;
    setTuneIndex(shortDiff.tune,TuneItem::FinalDrive,1); setTuneIndex(tallDiff.tune,TuneItem::FinalDrive,2);
    onTrack(shortDiff,{.throttle=.5f},60); onTrack(tallDiff,{.throttle=.5f},60);
    check(shortDiff.rpm>tallDiff.rpm+650.f && shortDiff.vz>tallDiff.vz, "short final drive multiplies wheel torque and RPM");
    for(int axle=1;axle<=2;++axle) {
        Car single; setTuneIndex(single.tune,TuneItem::Drive,axle);
        onTrack(single,{.throttle=1.f,.handbrake=true},180);
        const int driven=axle==1?0:2, held=axle==1?2:0;
        check(std::abs(single.wheels[driven].rimSpeed)>8.f && std::abs(single.wheels[held].rimSpeed)<.01f,
              "two-wheel-drive standing burnout follows the driven axle");
    }
    Car frontBias{.vz=25.f}, rearBias=frontBias;
    setTuneIndex(frontBias.tune,TuneItem::Brakes,1); setTuneIndex(rearBias.tune,TuneItem::Brakes,2);
    onTrack(frontBias,{.brake=.55f},120); onTrack(rearBias,{.brake=.55f},120);
    check(frontBias.vz+1.f<rearBias.vz && rearBias.wheels[2].rimSpeed+3.f<rearBias.wheels[0].rimSpeed,
          "brake package changes stopping power and rear lockup");
    Car quick, gentle; setTuneIndex(quick.tune,TuneItem::Steering,1); setTuneIndex(gentle.tune,TuneItem::Steering,2);
    onTrack(quick,{.steer=1.f},9); onTrack(gentle,{.steer=1.f},9);
    check(quick.steeringAngle>gentle.steeringAngle+.1f, "quick steering rack reaches more lock per tick");
    Car soft, firm; setTuneIndex(soft.tune,TuneItem::Suspension,1); setTuneIndex(firm.tune,TuneItem::Suspension,2);
    onTrack(soft,{},30); onTrack(firm,{},30);
    check(soft.wheels[0].compression>firm.wheels[0].compression+.04f, "long travel spring increases droop reserve");
    Car slick, looseTire; setTuneIndex(slick.tune,TuneItem::Tires,1); setTuneIndex(looseTire.tune,TuneItem::Tires,2);
    onTrack(slick,gas,360,level,loose); onTrack(looseTire,gas,360,level,loose);
    check(looseTire.vz>slick.vz+2.f, "loose compound grips gravel better than the tarmac slick");

    Car jumper{.z=-15.f,.vz=24.f};
    float airtime=0.f, apex=0.f, landing=0.f;
    bool ballistic = true;
    for (int i=0; i<600; ++i) {
        const float initialVy = jumper.verticalSpeed;
        onTrack(jumper,{},1,jump);
        if (jumper.airborne) {
            airtime += tick;
            apex = std::max(apex,jumper.y);
            ballistic &= std::abs((jumper.verticalSpeed-initialVy)/tick + 9.81f) < .02f;
            for (const auto& wheel : jumper.wheels) ballistic &= !wheel.grounded && wheel.normalLoad==0.f;
        }
        landing = std::max(landing,jumper.landingSpeed);
    }
    check(ballistic && airtime > 1.f && apex > 4.f, "ramp launches car with ballistic no-contact flight");
    check(landing > 5.f && !jumper.airborne && std::abs(jumper.y) < .03f && std::abs(jumper.verticalSpeed) < .05f,
          "landing absorbs impact and suspension settles");
    Car falling{.vz=14.f,.y=30.f}; Car freefall=falling;
    onTrack(falling,{.throttle=1.f,.steer=1.f,.boost=true},60); onTrack(freefall,{},60);
    check(falling.airborne && std::abs(falling.vz-freefall.vz)<.001f && std::abs(falling.yaw)<.001f,
          "airborne throttle and steering cannot accelerate the chassis");
    Car plunge{.y=1.5f,.pitch=.19f,.roll=.23f,.verticalSpeed=-108.f};
    float impact=0;
    for (int i=0;i<60;++i) {
        onTrack(plunge,{},1);
        impact=std::max(impact,plunge.landingSpeed);
        check(plunge.y>-.36f,"A hard tilted landing cannot pass through the floor between suspension samples");
    }
    check(impact>65.f && !plunge.airborne,"Swept landing reports the impact speed and retakes contact");
    Car cliff{.z=-1.98f,.vz=95.f,.y=4.f};
    onTrack(cliff,{},1,cliffFace);
    check(cliff.z < -1.31f && cliff.y<4.2f && cliff.vz<4.f && cliff.terrainImpact.speed>80.f,
          "Airborne wheels strike a cliff face before crossing its edge without teleporting to its top");
    Car groundedCliff{.z=-1.98f,.vz=95.f};
    onTrack(groundedCliff,{},1,cliffFace);
    check(groundedCliff.z < -1.31f && groundedCliff.y<.3f && groundedCliff.vz<4.f,
          "The same vertical face also stops grounded wheels before they enter the cliff");
    Car ridge{.z=-1.55f,.vz=145.f,.y=1.4f};
    onTrack(ridge,{},1,narrowBank);
    check(ridge.z < -1.30f && ridge.vz<8.f,"A narrow roadside berm between tick endpoints catches a fast airborne car");
    Car flying{.z=-1.55f,.vz=145.f,.y=5.f};
    onTrack(flying,{},1,narrowBank);
    check(flying.airborne && flying.vz>140.f && flying.terrainImpact.speed==0.f,"Clean clearance over the same bank remains ballistic");
    Car belowDeck{.z=-1.98f,.vz=95.f,.y=4.f};
    drive(belowDeck,{},cliffFace,tarmac,tick,{},level);
    check(belowDeck.z>-1.30f && belowDeck.y<4.2f,"An elevated driving deck retains its separate side collision geometry");
    Car deckLanding{.y=8.5f,.verticalSpeed=-108.f};
    for (int i=0;i<70;++i) {
        drive(deckLanding,{},raisedDeck,tarmac,tick,{},level);
        check(deckLanding.y>6.70f,"Swept upper deck contact catches a downward crossing from above");
    }
    return failures ? 1 : 0;
}
