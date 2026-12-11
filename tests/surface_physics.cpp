#include "world.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace fz;
constexpr float tick=1.f/120;
struct Strip {float x,z,yaw; Surface surface;};
// 75 m straight corridors in the shipped map, clear of junctions, standing water and props.
constexpr std::array strips{
    Strip{4101.3208f,1826.0098f,-3.071722f,Surface::Asphalt},
    Strip{7410.7314f,-1780.4402f,1.756899f,Surface::Gravel},
    Strip{7404.4526f,-6203.7378f,-2.121275f,Surface::Grass}
};
struct Stop {float metres{},grip{},rolling{}; int ticks{};};
Stop brake(int model,RallySetup setup,int tires,int differential,int antiRoll,const Strip& strip,RoadCondition weather) {
    Car car;
    car.modelIndex=model; car.setup=setup;
    setTuneIndex(car.tune,TuneItem::Tires,tires);
    setTuneIndex(car.tune,TuneItem::Differential,differential);
    setTuneIndex(car.tune,TuneItem::AntiRoll,antiRoll);
    car.x=strip.x; car.z=strip.z; car.y=driveHeight(car.x,car.z); car.yaw=strip.yaw;
    car.vx=std::sin(car.yaw)*(70.f/3.6f); car.vz=std::cos(car.yaw)*(70.f/3.6f);
    Stop result;
    for(int i=0;i<1200;++i) {
        const float x=car.x,z=car.z;
        drive(car,{.brake=1.f},driveHeight,driveSurface,tick,weather,groundHeight);
        for(const auto& w:car.wheels) {
            if(w.surface!=strip.surface || !std::isfinite(w.gripCoefficient) || !std::isfinite(w.normalLoad) ||
               !std::isfinite(w.rollingResistance) || w.normalLoad<0)
                throw std::runtime_error("Invalid wheel contact during mapped surface stop");
        }
        if(!i) {result.grip=car.wheels[0].gripCoefficient;result.rolling=car.wheels[0].rollingResistance;}
        result.metres+=std::hypot(car.x-x,car.z-z);
        if(std::hypot(car.vx,car.vz)<.5f) {
            if(!std::isfinite(result.metres) || result.metres<=0) throw std::runtime_error("Invalid stop distance");
            result.ticks=i+1;
            return result;
        }
    }
    throw std::runtime_error("Failed to stop within 10 seconds: "+std::string(carSpec(model).name)+
        ", setup "+std::to_string(int(setup))+", tires "+std::to_string(tires)+", surface "+std::to_string(int(strip.surface))+
        ", differential "+std::to_string(differential)+", anti-roll "+std::to_string(antiRoll)+", wetness "+std::to_string(weather.wetness)+", snow "+std::to_string(weather.snowCover)+
        ", final speed "+std::to_string(std::hypot(car.vx,car.vz))+" m/s");
}
// Cross the stage edge into the Foundry yard. Front and rear axles should
// independently pick up the loose shoulder and regain sealed grip on concrete.
void crossYard(RoadCondition weather) {
    Car car;
    car.x=4.5f; car.z=-26.f; car.yaw=iron::pi*.5f; car.vx=10;
    std::array<int,4> crossings{};
    bool splitAxles=false;
    for(int tickIndex=0;tickIndex<120;++tickIndex) {
        drive(car,{},driveHeight,driveSurface,tick,weather,groundHeight);
        for(size_t i=0;i<car.wheels.size();++i) {
            const auto& w=car.wheels[i];
            if(!w.grounded) throw std::runtime_error("Lost ground contact at Foundry shoulder");
            if(crossings[i]==0 && w.surface==Surface::Gravel) crossings[i]=1;
            else if(crossings[i]==1 && w.surface==Surface::Asphalt) crossings[i]=2;
        }
        splitAxles|=car.wheels[0].surface!=car.wheels[2].surface;
    }
    if(!splitAxles || !std::all_of(crossings.begin(),crossings.end(),[](int c){return c==2;}))
        throw std::runtime_error("Each axle must cross the gravel shoulder and regain grip in the concrete yard");
}

}

int main(int argc,char** argv) {
    const bool allBars=argc==2 && std::string_view(argv[1])=="--all-bars";
    const bool matrix=allBars || (argc==2 && std::string_view(argv[1])=="--matrix");
    if(argc>1 && !matrix) return 2;
    int stops=0;
    try {
        for(auto weather:{RoadCondition{},RoadCondition{1,0},RoadCondition{0,1}}) crossYard(weather);
        for(int bar=0;bar<(allBars?3:1);++bar) {
            int maximumTicks=0;
            float maximumDistance=0;
            for(int diff=0;diff<(matrix?3:1);++diff)
                for(int model=0;model<carCount;++model)
                    for(int setup=0;setup<(matrix?3:1);++setup)
                        for(int tires=0;tires<(matrix?3:1);++tires)
                            for(const auto& strip:strips) {
                                auto stop=[&](RoadCondition condition) {
                                    const auto result=brake(model,RallySetup(setup),tires,diff,bar,strip,condition);
                                    ++stops;
                                    maximumTicks=std::max(maximumTicks,result.ticks);
                                    maximumDistance=std::max(maximumDistance,result.metres);
                                    return result;
                                };
                                const auto dry=stop({}),wet=stop({1,0}),snow=stop({0,1});
                                if(!(wet.grip<dry.grip && snow.grip<dry.grip &&
                                     wet.rolling>dry.rolling && snow.rolling>dry.rolling &&
                                     wet.metres>dry.metres && snow.metres>dry.metres))
                                    throw std::runtime_error("Weather grip, drag or stopping distance failed for car "+std::to_string(model)+
                                        ", setup "+std::to_string(setup)+", tires "+std::to_string(tires)+", differential "+std::to_string(diff)+", anti-roll "+std::to_string(bar)+", surface "+std::to_string(int(strip.surface)));
                                if(!model && !setup && !tires && !diff && !bar)
                                    std::cout << "Surface " << int(strip.surface) << ", stock 70 km/h stop (m), dry/wet/snow: "
                                              << dry.metres << " / " << wet.metres << " / " << snow.metres << '\n';
                            }
            if(allBars) std::cout << "Anti-roll " << bar << ", maximum time " << maximumTicks*tick
                                  << " s, longest stop " << maximumDistance << " m" << std::endl;
        }
        std::cout << stops << " four-wheel stops on mapped surfaces\n";
    } catch (const std::exception& e) {std::cerr << e.what() << '\n';return 1;}
}
