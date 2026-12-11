#include "engine_sound.hpp"
#include "game.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <optional>

namespace {
using Block=std::array<float,4800>;
Block capture(const std::filesystem::path& assets,const fz::Car& car,std::optional<int> gearAfterWarmup={}) {
    fz::Game game;
    game.radioEnabled=false;
    game.car=car;
    fz::EngineSound mix(assets);
    const fz::Controls input{.throttle=.65f};
    mix.update(game,input,true);
    Block samples{};
    for(int i=0;i<4;++i) mix.render(samples.data(),samples.size());
    if(gearAfterWarmup) game.car.gear=*gearAfterWarmup;
    mix.update(game,input,true);
    mix.render(samples.data(),samples.size());
    for(const float s:samples) {
        if(!std::isfinite(s) || std::abs(s)>.951f) throw std::runtime_error("Invalid driving mix sample");
    }
    return samples;
}
void distinct(const char* label,const Block& a,const Block& b,float minimum) {
    double sum=0;
    for(size_t i=0;i<a.size();++i) { const float difference=a[i]-b[i]; sum+=difference*difference; }
    const double rms=std::sqrt(sum/a.size());
    std::cout<<label<<" RMS difference "<<rms<<'\n';
    if(rms<minimum) throw std::runtime_error(label);
}
}

int main(int argc,char** argv) {
    if(argc!=2) return 1;
    const auto assets=std::filesystem::path(argv[1]);
    fz::Car car;
    car.rpm=2600.f;
    const auto four=capture(assets,car);
    for(const int model:{2,6,8,10}) {
        car.modelIndex=model;
        distinct("Engine donor",four,capture(assets,car),.025f);
    }
    car.modelIndex=6;
    auto factory=capture(assets,car);
    fz::setTuneIndex(car.tune,fz::TuneItem::Engine,2);
    distinct("Fitted engine",factory,capture(assets,car),.025f);
    car={};
    car.vz=19.f;
    car.rpm=3200.f;
    for(auto& wheel:car.wheels) {
        wheel.rimSpeed=20.f;
        wheel.normalLoad=3000.f;
        wheel.grounded=true;
    }
    const auto road=capture(assets,car);
    for(auto& wheel:car.wheels) wheel.slip=.8f;
    distinct("Lateral slide and wheel lock",road,capture(assets,car),.015f);
    for(auto& wheel:car.wheels) { wheel.slip=0; wheel.surface=fz::Surface::Gravel; }
    const auto gravel=capture(assets,car);
    distinct("Gravel road bed",road,gravel,.015f);
    for(auto& wheel:car.wheels) wheel.surface=fz::Surface::Grass;
    distinct("Grass road bed",gravel,capture(assets,car),.015f);
    for(auto& wheel:car.wheels) wheel.surface=fz::Surface::Asphalt;
    fz::setTuneIndex(car.tune,fz::TuneItem::Tires,2);
    distinct("Loose tread on pavement",road,capture(assets,car),.008f);
    for(auto& wheel:car.wheels) wheel.grounded=false;
    const auto airborne=capture(assets,car);
    for(auto& wheel:car.wheels) { wheel.surface=fz::Surface::Gravel; wheel.slip=1.f; }
    if(airborne!=capture(assets,car)) throw std::runtime_error("Airborne tire noise");
    distinct("Road noise ends at liftoff",road,airborne,.008f);
    const auto forward=capture(assets,car);
    distinct("Gear engagement",forward,capture(assets,car,2),.005f);
    car.gear=-1;
    distinct("Reverse transmission",forward,capture(assets,car),.008f);
}
