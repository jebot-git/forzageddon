#include "environment.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

using namespace fz;

int main() {
    int failures=0;
    const auto check=[&](bool ok,const char* label) {
        if(!ok) {std::cerr<<label<<'\n'; ++failures;}
    };
    Environment sky;
    check(sky.weather==Weather::Clear && sky.hour==14. && sky.daylight>.99f && sky.road.wetness==0.f,
          "starts with dry afternoon conditions");
    sky.cycleWeather();
    check(sky.weather==Weather::Rain && sky.rain==0.f,"manual front starts without a precipitation jump");
    sky.update(1.f);
    check(sky.rain>.1f && sky.rain<.5f && sky.road.wetness>0 && sky.road.wetness<sky.rain,
          "rain begins before the surface saturates");
    sky.update(59.f);
    check(sky.rain>.99f && sky.road.wetness>.9f,"sustained rain saturates the road");
    const float soaked=sky.road.wetness;
    sky.setWeather(Weather::Clear);
    sky.update(12.f);
    check(sky.rain<.03f && sky.road.wetness<soaked && sky.road.wetness>.7f,"water remains after the storm");
    sky.setWeather(Weather::Snow,true);
    check(sky.snow==1 && sky.road.snowCover==1 && sky.fog>.4f,"mature snow preset is covered and visibly snowy");
    sky.setWeather(Weather::Rain);
    sky.update(25.f);
    check(sky.snow<.01f && sky.road.snowCover<.5f && sky.road.wetness>.7f,"rain melts ground snow into water");
    sky.setWeather(Weather::Clear,true);
    sky.cycleWeather(); sky.cycleWeather(); sky.cycleWeather(); sky.cycleWeather();
    check(sky.weather==Weather::Clear,"four weather selections cycle back to clear");
    sky.setWeather(Weather::Fog,true); sky.update(15.f);
    check(sky.fog>.8f && !sky.rain && !sky.snow && !sky.road.wetness,"fog limits visibility without adding rain or snow");

    sky.setHour(-1.f); check(sky.hour==23. && sky.daylight<.01f,"night wraps from negative hours");
    sky.setHour(14.f); sky.cycleTime();
    check(sky.hour==14.,"manual time advance begins without a clock jump");
    sky.update(.5f);
    check(sky.hour>14.1 && sky.hour<17.,"time moves smoothly toward the next scene");
    sky.cycleTime(); sky.update(10.f);
    check(sky.hour>.1 && sky.hour<.5 && sky.daylight<.01f,"second time input advances to midnight");
    sky.setHour(0);
    for(int i=0;i<24;++i) {
        sky.setHour(float(i));
        const float norm=sky.sunX*sky.sunX+sky.sunY*sky.sunY+sky.sunZ*sky.sunZ;
        check(std::abs(norm-1.f)<.00001f && sky.daylight>=0 && sky.daylight<=1,"solar direction stays normalized");
    }
    sky.setHour(23.75f); sky.update(20.f);
    check(std::abs(sky.hour-.25)<.0001,"solar day crosses midnight without manual input");
    sky.setHour(36); check(sky.hour==12 && sky.sunY>.9f,"noon after a whole day");
    sky.update(std::numeric_limits<float>::quiet_NaN()); sky.update(-3);
    check(sky.hour==12,"invalid timestep leaves clock untouched");

    Environment longRun;
    std::array<bool,4> seen{};
    for(int i=0;i<510;++i) {
        longRun.update(1.f); seen[static_cast<int>(longRun.weather)]=true;
        check(longRun.road.wetness>=0 && longRun.road.wetness<=1 && longRun.road.snowCover>=0 && longRun.road.snowCover<=1,
              "surface history stays bounded across natural fronts");
    }
    for(bool seenWeather:seen) check(seenWeather,"natural sequence visits each weather type");
    Environment ticks,batch;
    ticks.setWeather(Weather::Rain); batch.setWeather(Weather::Rain);
    for(int i=0;i<3600;++i) ticks.update(1.f/120.f);
    batch.update(30.f);
    check(std::abs(ticks.hour-batch.hour)<.0001 && std::abs(ticks.road.wetness-batch.road.wetness)<.02f
          && std::abs(ticks.rain-batch.rain)<.0001f,"road and sky evolve consistently across update rates");
    return failures?1:0;
}
