#include "engine_sound.hpp"
#include "game.hpp"
#include "region.hpp"
#include <stdexcept>
#include <array>
#include <algorithm>
#include <cmath>
#include <fstream>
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
float impactAt(const std::filesystem::path& assets,float distance) {
    fz::Game game;
    game.radioEnabled=false;
    fz::EngineSound sound(assets);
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
float contactLevel(const std::filesystem::path& assets,fz::ContactMaterial material,float distance,float speed) {
    fz::Game game;
    game.radioEnabled=false;
    game.car.damage.totalled=true;
    fz::EngineSound mix(assets);
    game.mayhem.recentContacts[0]={material,game.car.x+distance,game.car.z,speed};
    game.mayhem.contactCount=1;
    mix.update(game,{},true);
    float peak=0.f;
    for(int i=0;i<28;++i) {
        peak=std::max(peak,render(mix));
        mix.update(game,{},true);
    }
    if(render(mix)>.001f) throw std::runtime_error("Old contact recording replayed");
    return peak;
}
void recordedContacts(const std::filesystem::path& assets) {
    using enum fz::ContactMaterial;
    for(const auto material:{Bodywork,Wood,Plastic,Water}) {
        const float strong=contactLevel(assets,material,0.f,22.f);
        const float weak=contactLevel(assets,material,0.f,3.f);
        const float distant=contactLevel(assets,material,90.f,22.f);
        if(strong<.025f || weak>strong*.45f || distant>strong*.3f)
            throw std::runtime_error("Contact recording volume does not follow impact or distance");
    }
}
void rainfall(const std::filesystem::path& assets) {
    fz::Game game;
    game.radioEnabled=false;
    game.car.damage.totalled=true;
    fz::EngineSound mix(assets);
    game.environment.setWeather(fz::Weather::Clear,true);
    mix.update(game,{},true);
    if(render(mix)>.001f) throw std::runtime_error("Rain ambience playing in clear weather");
    game.environment.setWeather(fz::Weather::Rain,true);
    mix.update(game,{},true);
    float peak=0.f;
    for(int i=0;i<12;++i) peak=std::max(peak,render(mix));
    if(peak<.004f || peak>.12f) throw std::runtime_error("Parked car rain level failed");
    game.environment.setWeather(fz::Weather::Fog,true);
    mix.update(game,{},true);
    for(int i=0;i<10;++i) render(mix);
    if(render(mix)>.001f) throw std::runtime_error("Rain ambience persists in fog");
}
void passingSpectators(const std::filesystem::path& assets) {
    fz::Game game;
    game.radioEnabled=false;
    game.mode=fz::Mode::Circuit;
    game.car.vz=12.f;
    auto& spectator=game.mayhem.add(fz::ActorKind::Pedestrian,game.car.x+4.f,game.car.z,0.f,0.f,0.f);
    spectator.courseIndex=0;
    spectator.pedestrian=fz::PedestrianStyle::Spectator;
    fz::EngineSound withCrowd(assets),withoutCrowd(assets);
    withCrowd.update(game,{},true);
    spectator.panicTime=1.f;
    withoutCrowd.update(game,{},true);
    std::array<float,4800> heard{},quiet{};
    float peak=0.f;
    for(int i=0;i<8;++i) {
        withCrowd.render(heard.data(),int(heard.size()));
        withoutCrowd.render(quiet.data(),int(quiet.size()));
        for(size_t j=0;j<heard.size();++j) peak=std::max(peak,std::abs(heard[j]-quiet[j]));
    }
    if(peak<.015f) throw std::runtime_error("Calm trackside spectator inaudible");
    game.worldTime+=1.f;
    withCrowd.update(game,{},true);
    for(int i=0;i<15;++i) {
        withCrowd.render(heard.data(),int(heard.size()));
        withoutCrowd.render(quiet.data(),int(quiet.size()));
    }
    for(size_t j=0;j<heard.size();++j)
        if(std::abs(heard[j]-quiet[j])>.001f)
            throw std::runtime_error("Fleeing spectator kept applauding");
}
using PaceDurations = std::array<float,int(fz::PaceVoice::Count)>;
PaceDurations paceDurations(const std::filesystem::path& assets) {
    PaceDurations duration{};
    for(size_t i=0;i<fz::paceClipNames.size();++i) {
        const auto file=assets/"audio"/(std::string("pace_")+fz::paceClipNames[i]+".pcm");
        std::ifstream pcm(file,std::ios::binary);
        unsigned char bytes[2]{};
        double energy=0.;
        int count=0;
        while(pcm.read(reinterpret_cast<char*>(bytes),2)) {
            const float sample=float(static_cast<int16_t>(bytes[0]|(bytes[1]<<8)))/32768.f;
            if(std::abs(sample)>.823f) throw std::runtime_error("Clipped pace clip: "+file.string());
            energy+=sample*sample;
            ++count;
        }
        const double rms=std::sqrt(energy/std::max(1,count));
        if(rms<.105 || rms>.122) throw std::runtime_error("Mismatched pace clip level: "+file.string());
        duration[i+1]=count/24000.f;
    }
    return duration;
}
void checkRoutes(const PaceDurations& duration,float speed) {
    for(const auto& site:fz::raceSites()) {
        if(site.mode!=fz::Mode::Rally) continue;
        fz::Game game;
        fz::PaceNotes notes;
        for(size_t i=0;i<duration.size();++i) notes.setDuration(fz::PaceVoice(i),duration[i]);
        float previousEnd=duration[int(fz::PaceVoice::Ready)];
        game.start(site.mode,site.routeIndex);
        if(notes.update(game).note!=fz::PaceVoice::Ready)
            throw std::runtime_error("Missing initial pace note for "+site.name);
        int left=0,right=0,finish=0;
        std::vector<fz::PaceVoice> junctionCalls;
        std::vector<std::pair<float,float>> junctionSpeech;
        float metres=0.f;
        const auto& path=site.regionIndex>=0 ? fz::regionRoutes()[site.regionIndex].path : fz::roads().back().points;
        const auto walk=[&](fz::RoadPoint a,fz::RoadPoint b) {
            const float dx=b.x-a.x,dz=b.z-a.z;
            const float length=std::hypot(dx,dz);
            const int count=std::max(1,int(std::ceil(length/2.f)));
            for(int i=1;i<=count;++i) {
                const float t=float(i)/count;
                const fz::RoadPoint here{a.x+t*dx,a.z+t*dz};
                game.car.x=here.x;game.car.z=here.z;
                game.car.vx=length>0.f?dx*speed/length:0.f;
                game.car.vz=length>0.f?dz*speed/length:0.f;
                game.worldTime+=length/(speed*count);
                if(const auto* gate=game.target(); gate && std::hypot(here.x-gate->x,here.z-gate->z)<6.f) {
                    if(game.checkpoint+1<int(game.gates().size())) ++game.checkpoint;
                }
                const auto cue=notes.update(game);
                const auto call=cue.note;
                if(call!=fz::PaceVoice::None) {
                    if(game.worldTime<previousEnd+.20f) throw std::runtime_error("Overlapping pace calls on "+site.name);
                    previousEnd=game.worldTime+duration[int(call)]+duration[int(cue.distance)];
                }
                if(call>=fz::PaceVoice::JunctionLeft) {
                    const float start=metres+t*length;
                    junctionCalls.push_back(call);
                    junctionSpeech.emplace_back(start,start+speed*(previousEnd-game.worldTime));
                }
                left+=call>=fz::PaceVoice::Left5 && call<=fz::PaceVoice::HairpinLeft;
                right+=call>=fz::PaceVoice::Right5 && call<=fz::PaceVoice::HairpinRight;
                finish+=call==fz::PaceVoice::Finish;
            }
            metres+=length;
        };
        // Start on the legacy route at the actual spawn, which lies near its first segment.
        size_t first=1;
        if(site.regionIndex<0) {
            const auto nearest=std::min_element(path.begin(),path.end(),[&](auto a,auto b) {
                return std::hypot(a.x-site.start.x,a.z-site.start.z)<std::hypot(b.x-site.start.x,b.z-site.start.z);
            });
            first=std::min(path.size()-1,size_t(nearest-path.begin()+1));
        }
        walk({site.start.x,site.start.z},path[first]);
        for(size_t i=first+1;i<path.size();++i) walk(path[i-1],path[i]);
        std::cout<<site.name<<" co-driver calls at "<<speed<<" m/s: "<<left<<" left, "<<right<<" right, "
                 <<junctionCalls.size()<<" junction or hazard directions, "<<finish<<" finish\n";
        if(!left || !right || finish!=1) throw std::runtime_error("Missing route-specific pace calls for "+site.name);
        using enum fz::PaceVoice;
        std::vector<fz::PaceVoice> expected;
        std::vector<float> mappedMetres;
        if(site.name=="Pantperthog 2007 Section") {
            expected={HairpinJunctionLeft,KeepLeft,JunctionLeft,DropLeft,JunctionLeft};
        } else if(site.name=="Dyfi Main 1998 Section") {
            expected={JunctionRight,JunctionRight,JunctionStraight,KeepRight};
        } else if(site.name=="Dyfi Main 2007 Section") {
            expected={HairpinRightDrop,JunctionRight}; mappedMetres={936.f,2627.f};
        } else if(site.name=="Great Orme 2011 Section") {
            expected={KeepRight}; mappedMetres={1367.f};
        } else if(site.name=="Mydroilyn 2025 Section") {
            expected={JunctionLeft,JunctionStraight,KeepRight}; mappedMetres={1144.f,3049.f,4165.f};
        } else if(site.name=="Nant y Moch 2025 Section") {
            expected={JunctionStraight,OntoDam}; mappedMetres={1477.f,2298.f};
        } else if(site.name=="Y Diafol 2025 Section") {
            expected={KeepRight,Bridge}; mappedMetres={1975.f,3206.f};
        }
        if(junctionCalls!=expected)
            throw std::runtime_error("Wrong feature call count or order for "+site.name+" at "+std::to_string(speed));
        for(size_t i=0;i<mappedMetres.size();++i) {
            const auto [start,end]=junctionSpeech.at(i);
            if(start<mappedMetres[i]-7.f*speed || end>mappedMetres[i]-.5f*speed)
                throw std::runtime_error("Mistimed feature at "+std::to_string(mappedMetres[i])+" m on "+site.name+
                                         " at "+std::to_string(speed)+" m/s (speech from "+std::to_string(start)+
                                         " to "+std::to_string(end)+" m)");
        }
        game.start(site.mode,site.routeIndex);
        if(notes.update(game).note!=fz::PaceVoice::Ready)
            throw std::runtime_error("Rally restart did not replay introduction");
    }

}
void rallyVoice(const std::filesystem::path& assets) {
    const auto duration=paceDurations(assets);
    for(float speed:{12.f,20.f,35.f}) checkRoutes(duration,speed);
    fz::EngineSound voice(assets);
    fz::Game game;
    game.radioEnabled=false;
    game.start(fz::Mode::Rally);
    game.car.damage.totalled=true; // Isolate speech from engine and wind.
    voice.update(game,{},true);
    float peak=0.f;
    for(int i=0;i<8;++i) peak=std::max(peak,render(voice));
    if(peak<.015f) throw std::runtime_error("Pace note introduction inaudible in game mix");
    game.start(fz::Mode::Roam);
    game.car.damage.totalled=true;
    voice.update(game,{},true);
    if(render(voice)>.001f) throw std::runtime_error("Pace note kept playing after leaving the rally");
}
}
int main(int argc,char** argv) {
    if(argc!=2) return 1;
    rallyVoice(argv[1]);
    recordedContacts(argv[1]);
    rainfall(argv[1]);
    passingSpectators(argv[1]);
    const float near=impactAt(argv[1],0),distant=impactAt(argv[1],90);
    if(near>.12f && distant<near*.5f) return 0;
    std::cerr<<"Explosion levels "<<near<<" / "<<distant<<'\n';
    return 1;
}
