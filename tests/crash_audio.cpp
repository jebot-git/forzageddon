#include "engine_sound.hpp"
#include "game.hpp"
#include <stdexcept>
#include <array>
#include <cmath>
#include <iostream>

namespace {
float render(fz::EngineSound& sound) {
    std::array<float,4800> samples;
    sound.render(samples.data(),static_cast<int>(samples.size()));
    float power=0;
    for(float sample:samples) {
        if(!std::isfinite(sample) || std::abs(sample)>.96f) throw std::runtime_error("Invalid crash mix");
        power+=sample*sample;
    }
    return std::sqrt(power/samples.size());
}
float impactAt(float distance) {
    fz::Game game;
    fz::EngineSound sound;
    game.car.damage.totalled=true;
    game.mayhem.score.explosions=1;
    game.mayhem.explosions.push_back({game.car.x+distance,game.car.y+.75f,game.car.z,0,8,false});
    sound.update(game,{},true);
    float attack=render(sound);
    for(int i=0;i<30;++i) {
        sound.update(game,{.throttle=1.f},true);
        render(sound);
    }
    if(render(sound)>.001f) throw std::runtime_error("Stopped engine or old explosion still audible");
    game.recover();
    sound.update(game,{.throttle=1.f},true);
    if(render(sound)<.025f) throw std::runtime_error("Recovered engine silent");
    return attack;
}
}
int main() {
    const float near=impactAt(0),distant=impactAt(90);
    if(near>.12f && distant<near*.5f) return 0;
    std::cerr<<"Explosion levels "<<near<<" / "<<distant<<'\n';
    return 1;
}
