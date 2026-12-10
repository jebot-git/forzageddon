#include "environment.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace fz {
namespace {
struct Sky { float cloud, fog, rain, snow; };
constexpr Sky clear{.10f,.025f,0,0};
Sky forecast(Weather weather) {
    switch(weather) {
        case Weather::Rain: return {.94f,.31f,1,0};
        case Weather::Fog: return {.72f,.91f,0,0};
        case Weather::Snow: return {.87f,.52f,0,1};
        default: return clear;
    }
}
// The clear gaps let the surface drain between storms. Fog can outlast rain.
struct Front { Weather weather; float seconds; };
constexpr std::array<Front,8> fronts{{
    {Weather::Rain,92}, {Weather::Fog,65}, {Weather::Clear,115}, {Weather::Snow,95},
    {Weather::Clear,90}, {Weather::Fog,60}, {Weather::Rain,80}, {Weather::Clear,115}
}};
double wrapHour(double hour) {
    return hour-24.*std::floor(hour/24.);
}
}

const char* weatherName(Weather weather) {
    switch(weather) {
        case Weather::Rain: return "RAIN";
        case Weather::Fog: return "FOG";
        case Weather::Snow: return "SNOW";
        default: return "CLEAR";
    }
}
Environment::Environment() {
    setWeather(Weather::Clear,true);
    nextFront=100.;
    setHour(14.f);
}
void Environment::setHour(float localHour) {
    if(!std::isfinite(localHour)) return;
    hour=wrapHour(localHour);
    timeSkip=0.;
    updateLight();
}
void Environment::cycleTime() {
    // When cycling repeatedly, advance from the requested future time.
    const double current=hour+timeSkip;
    timeSkip=6.*(std::floor((current+.001)/6.)+1.)-hour;
}
void Environment::updateLight() {
    const double angle=(hour-6.)*std::numbers::pi/12.;
    const float elevation=static_cast<float>(std::sin(angle));
    sunX=static_cast<float>(std::cos(angle));
    sunY=.92f*elevation;
    sunZ=.39191836f*elevation;
    const float t=std::clamp((sunY+.10f)/.42f,0.f,1.f);
    daylight=t*t*(3.f-2.f*t);
}
void Environment::setWeather(Weather next,bool immediate) {
    weather=next;
    nextFront=120.;
    if(immediate) {
        const auto target=forecast(next);
        cloud=target.cloud; fog=target.fog; rain=target.rain; snow=target.snow;
        road.wetness=rain+.15f*snow;
        road.snowCover=snow;
    }
}
void Environment::cycleWeather() {
    setWeather(static_cast<Weather>((static_cast<int>(weather)+1)%4));
}
void Environment::update(float seconds) {
    if(!std::isfinite(seconds) || seconds<=0) return;
    // Small chunks keep rain accumulation and snowmelt consistent during long catch-up updates.
    for(double left=std::min(double(seconds),3600.); left>0.;) {
        if(nextFront<=0.) {
            const Front& f=fronts[frontIndex++%fronts.size()];
            weather=f.weather; nextFront=f.seconds;
        }
        const float dt=static_cast<float>(std::min({left,1.,nextFront}));
        left-=dt; nextFront-=dt;
        const double skip=std::min(timeSkip,double(dt)*1.5);
        timeSkip-=skip;
        hour=wrapHour(hour+dt/40.+skip);
        updateLight();
        const auto target=forecast(weather);
        const float blend=-std::expm1(-dt/3.f);
        cloud+=blend*(target.cloud-cloud); fog+=blend*(target.fog-fog);
        rain+=blend*(target.rain-rain); snow+=blend*(target.snow-snow);
        const float cover=road.snowCover;
        const float melt=std::min(cover,dt*(1.f-snow)*(.003f+.009f*daylight+.024f*rain));
        road.snowCover=std::clamp(cover+dt*.038f*snow*(1.f-cover)-melt,0.f,1.f);
        const float water=road.wetness;
        const float drain=(1.f-rain)*(.003f+.008f*daylight*(1.f-cloud));
        road.wetness=std::clamp(water+dt*(.055f*rain*(1.f-water)-drain*water)+.78f*melt,0.f,1.f);
    }
}
} // namespace fz
