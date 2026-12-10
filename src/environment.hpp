#pragma once

namespace fz {
enum class Weather { Clear, Rain, Fog, Snow };
const char* weatherName(Weather);

struct RoadCondition {
    float wetness{}, snowCover{}; // Depth fractions, 0 dry/bare to 1 saturated/covered.
};

class Environment {
public:
    Environment();
    Weather weather{Weather::Clear}; // Destination of the current atmospheric transition.
    double hour{}; // Local solar time in [0,24).
    float daylight{}, sunX{}, sunY{}, sunZ{}; // Normalized sun direction and sunlight above the horizon.
    float cloud{}, fog{}, rain{}, snow{}; // Continuously varying visual intensities, 0..1.
    RoadCondition road;
    void update(float seconds);
    void setWeather(Weather next,bool immediate=false);
    void cycleWeather();
    void setHour(float localHour);
    void cycleTime(); // Smoothly advance to dawn, noon, dusk or midnight.
private:
    void updateLight();
    double nextFront{100.}, timeSkip{}; // Real seconds to next front, solar hours to add.
    unsigned frontIndex{};
};
} // namespace fz
