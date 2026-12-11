#include "engine_sound.hpp"
#include "radio_region.hpp"
#include "game.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <string_view>
#include <stdexcept>

namespace fz {
namespace {
constexpr int clipRate=24000;
constexpr float sampleStep=clipRate/48000.f;
}

EngineSound::Clip::Clip(const std::filesystem::path& path,bool loop):looping(loop) {
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    const auto size=input.tellg();
    if(size<4 || size>clipRate*2*30 || size%2!=0)
        throw std::runtime_error("Invalid driving audio clip "+path.string());
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    input.seekg(0);
    if(!input.read(reinterpret_cast<char*>(bytes.data()),size))
        throw std::runtime_error("Cannot read driving audio clip "+path.string());
    pcm.resize(bytes.size()/2);
    for(size_t i=0;i<pcm.size();++i)
        pcm[i]=static_cast<std::int16_t>(bytes[2*i]|(unsigned(bytes[2*i+1])<<8));
    cursor=looping?0:double(pcm.size());
}

float EngineSound::Clip::next(float rate) {
    const auto i=static_cast<size_t>(cursor);
    if(i>=pcm.size()) return 0.f;
    const auto tail=i+1<pcm.size()?pcm[i+1]:looping?pcm.front():0;
    const float value=std::lerp(float(pcm[i]),float(tail),float(cursor-i))/32768.f;
    cursor+=rate*sampleStep;
    if(looping && cursor>=pcm.size()) cursor-=pcm.size();
    return value;
}

EngineSound::EngineSound(const std::filesystem::path& assets):
    radio(assets),
    engines{Clip(assets/"audio/engine.pcm",true), Clip(assets/"audio/engine_i5.pcm",true),
            Clip(assets/"audio/engine_v6.pcm",true), Clip(assets/"audio/engine_v8.pcm",true),
            Clip(assets/"audio/engine_diesel.pcm",true)},
    engineLoad(assets/"audio/engine_load.pcm",true),v8Load(assets/"audio/engine_v8_load.pcm",true),
    tires(assets/"audio/skid.pcm",true),
    wind(assets/"audio/wind.pcm",true),boost(assets/"audio/boost.pcm",true),
    thud(assets/"audio/thud.pcm",false),
    explosion(assets/"audio/explosion.pcm",false),
    rolling{Clip(assets/"audio/tire_asphalt.pcm",true), Clip(assets/"audio/tire_gravel.pcm",true),
            Clip(assets/"audio/tire_grass.pcm",true)},
    shift(assets/"audio/gear_shift.pcm",false),reverse(assets/"audio/gear_reverse.pcm",true),
    rainRoof(assets/"audio/rain_roof.pcm",true),applause(assets/"audio/spectator_claps.pcm",true),
    contactClips{{{assets/"audio/crash.pcm",false},{assets/"audio/post_snap.pcm",false},
                  {assets/"audio/cone_hit.pcm",false},{assets/"audio/water_entry.pcm",false}}} {
    for(size_t i=0;i<paceClipNames.size();++i) {
        voice[i+1].emplace(assets/"audio"/(std::string("pace_")+paceClipNames[i]+".pcm"),false);
        paceNotes.setDuration(PaceVoice(i+1),float(voice[i+1]->pcm.size())/clipRate);
    }
}

void EngineSound::playVoice(int clip) {
    speaking=clip;
    if(speaking) voice[speaking]->trigger();
}

void EngineSound::updateContacts(const Game& game,bool driving) {
    if(contactRun!=game.runSerial()) {
        contactRun=game.runSerial();
        lastContact=0;
        for(auto& volume:pendingContact) volume=-1.f;
    }
    const auto& contacts=game.mayhem.recentContacts;
    const unsigned end=game.mayhem.contactCount;
    const unsigned count=std::min(end-lastContact,unsigned(contacts.size()));
    lastContact=end;
    if(!driving) return;
    std::array<float,size_t(ContactMaterial::Count)> peak{};
    for(unsigned n=end-count;n!=end;++n) {
        const auto& event=contacts[n%contacts.size()];
        const float distance=std::hypot(event.x-game.car.x,event.z-game.car.z);
        const float gain=std::clamp(.15f+event.severity*.045f,.15f,1.f)/(1.f+.045f*distance);
        auto& loudest=peak[size_t(event.material)];
        loudest=std::max(loudest,gain);
    }
    for(size_t i=0;i<peak.size();++i) if(peak[i]>0.f) {
        auto pending=pendingContact[i].load(std::memory_order_relaxed);
        while(peak[i]>pending && !pendingContact[i].compare_exchange_weak(pending,peak[i])) {}
    }
}

void EngineSound::update(const Game& game,const Controls& input,bool driving) {
    if (driving && game.mode==Mode::Rally) {
        const auto call=paceNotes.update(game);
        if(call.note!=PaceVoice::None) voiceCommand=int(call.note)*256+int(call.distance);
    } else if(voiceRun!=game.runSerial() || game.mode!=Mode::Rally || !game.finished) {
        voiceCommand=-1;
    }
    voiceRun=game.runSerial();
    const auto& car=game.car;
    const auto& score=game.mayhem.score;
    const float speed=std::min(std::hypot(car.vx,car.vz),100.f);
    const bool running=!car.damage.totalled;
    engineRunning=running;
    radio.select(driving && running && game.radioEnabled
                 ? static_cast<int>(radioRegionAt(car.x,car.z)) : -1);
    const float loadNow=driving && running?std::clamp(input.throttle,0.f,1.f):0.f;
    const bool boosting=driving && game.nitro.active;
    const int cylinders=engineCylinders(car.tune,car.modelIndex);
    const auto& spec=carSpec(car.modelIndex);
    const int engineOption=tuneIndex(car.tune,TuneItem::Engine);
    const bool diesel=engineOption==0 && std::string_view(spec.engineName).find("DIESEL")!=std::string_view::npos;
    selectedMotor=diesel?Diesel:cylinders==8?Eight:cylinders==6?Six:cylinders==5?Five:Four;
    const float revs=std::clamp(car.rpm,700.f,9000.f)/950.f;
    pitch=std::clamp(std::pow(revs,.68f),.7f,4.6f);
    const float powerWeight=ratedPowerKw(car.tune,car.modelIndex)*1000.f/vehicleMass(car.setup,car.modelIndex);
    pedal=loadNow*std::clamp(.65f+powerWeight*.00135f,.7f,1.12f)*(car.shiftTime>0.f?.22f:1.f);

    const int tireOption=tuneIndex(car.tune,TuneItem::Tires);
    const bool looseTread=tireOption==2 || (tireOption==0 && car.setup!=RallySetup::Tarmac);
    const float wheelLoad=vehicleMass(car.setup,car.modelIndex)*9.81f*.25f;
    const auto layout=driveLayout(car.tune,car.modelIndex);
    float pavedSlip=0.f,shaftSpeed=0.f;
    int drivenWheels=0;
    std::array<float,3> surfaceLevels{};
    for(size_t i=0;i<car.wheels.size();++i) {
        const auto& wheel=car.wheels[i];
        if(layout==DriveLayout::AWD || (layout==DriveLayout::FWD)==(i<2)) {
            shaftSpeed+=std::abs(wheel.rimSpeed);
            ++drivenWheels;
        }
        if(!driving || !wheel.grounded) continue;
        const float pressure=.25f*std::clamp(wheel.normalLoad/wheelLoad,0.f,1.8f);
        const float velocity=std::max(speed,std::abs(wheel.rimSpeed));
        const float travel=std::clamp(velocity/20.f,0.f,1.f);
        const float slide=std::clamp((wheel.slip-.09f)*2.1f,0.f,1.f)*std::min(velocity/3.f,1.f);
        const auto surface=static_cast<size_t>(wheel.surface);
        const float treadGain=wheel.surface==Surface::Asphalt?(looseTread?1.35f:.85f):(looseTread?1.1f:.94f);
        surfaceLevels[surface]+=pressure*treadGain*(travel+(surface?slide*.85f:0.f));
        if(wheel.surface==Surface::Asphalt) pavedSlip+=pressure*slide;
    }
    for(size_t i=0;i<surfaceLevels.size();++i) rollTarget[i]=std::min(surfaceLevels[i],1.3f);
    slip=std::min(pavedSlip*(tireOption==1?1.12f:looseTread?.72f:1.f),1.f);
    treadRate=std::clamp(.65f+speed*.019f+(looseTread?.10f:0.f),.60f,1.75f);
    reverseTarget=driving && running && car.gear<0?std::clamp(shaftSpeed/(drivenWheels*12.f),0.f,1.f):0.f;
    if(driving && running && transmissionRun==game.runSerial() && previousModel==car.modelIndex && previousGear!=car.gear)
        shiftCommand=isManual(car.tune)?1.f:.65f;
    previousGear=car.gear;
    previousModel=driving?car.modelIndex:-1;
    transmissionRun=game.runSerial();
    jet=boosting?1.f:0.f;
    air = std::min(speed / 48.f + (boosting ? 0.3f : 0.f), 1.f);
    rainfall=driving?game.environment.rain:0.f;
    if(!driving || !game.racing() || game.finished || !running || speed<4.f) {
        crowd=0.f;
        nextCrowdCheck=game.worldTime;
    } else if(game.worldTime>=nextCrowdCheck || game.runSerial()!=contactRun) {
        nextCrowdCheck=game.worldTime+.12f;
        float nearestSquared=28.f*28.f;
        for(const auto& actor:game.mayhem.actors) {
            if(actor.courseIndex<0 || actor.kind!=ActorKind::Pedestrian ||
               actor.pedestrian!=PedestrianStyle::Spectator || !actor.active || actor.panicTime>0.f) continue;
            const float dx=actor.x-car.x,dz=actor.z-car.z;
            nearestSquared=std::min(nearestSquared,dx*dx+dz*dz);
        }
        crowd=1.f-std::sqrt(nearestSquared)/28.f;
    }
    updateContacts(game,driving);
    if (score.kills > lastKills) newKill = true;
    if(score.explosions>lastExplosions) {
        const auto& events=game.mayhem.explosions;
        const size_t count=std::min(events.size(),size_t(score.explosions-lastExplosions));
        float peak=0;
        for(size_t i=events.size()-count;i<events.size();++i) {
            const float distance=std::hypot(events[i].x-car.x,events[i].z-car.z);
            peak=std::max(peak,1.f/(1.f+.035f*distance));
        }
        newBlast=peak;
    }
    lastExplosions=score.explosions;
    lastKills = score.kills;
}

void EngineSound::render(float* samples,int frames) {
    const float rateTarget=pitch.load(std::memory_order_relaxed),loadTarget=pedal.load(std::memory_order_relaxed);
    const float skidTarget=slip.load(std::memory_order_relaxed),windTarget=air.load(std::memory_order_relaxed);
    const float jetTarget=jet.load(std::memory_order_relaxed);
    const float rollRateTarget=treadRate.load(std::memory_order_relaxed);
    const float reverseGain=reverseTarget.load(std::memory_order_relaxed);
    std::array<float,3> rollGains;
    for(size_t i=0;i<rollGains.size();++i) rollGains[i]=rollTarget[i].load(std::memory_order_relaxed);
    const int motorIndex=selectedMotor.load(std::memory_order_relaxed);
    if(motorIndex!=playingMotor) { fadingMotor=playingMotor; playingMotor=motorIndex; motorBlend=0.f; }
    if(const float gain=shiftCommand.exchange(0.f); gain>0.f) { shiftGain=gain; shift.trigger(); }
    const float running=engineRunning.load(std::memory_order_relaxed)?1.f:0.f;
    if(float volume=newBlast.exchange(0.f); volume>0.f) {
        blastGain=volume;
        explosion.trigger();
    }
    const float rainTarget=rainfall.load(std::memory_order_relaxed),crowdTarget=crowd.load(std::memory_order_relaxed);
    for(size_t i=0;i<contactClips.size();++i) {
        const float volume=pendingContact[i].exchange(0.f);
        if(volume<0.f) contactGain[i]=0.f;
        else if(volume>0.f) { contactGain[i]=volume; contactClips[i].trigger(); }
    }
    if(newKill.exchange(false)) thud.trigger();
    if(const int command=voiceCommand.exchange(0); command!=0) {
        following=command>0 ? command/256 : 0;
        const int prefix=command>0 ? command%256 : 0;
        if(prefix) playVoice(prefix);
        else { playVoice(following); following=0; }
    }
    std::fill_n(samples,frames,0.f);
    radio.mix(samples,frames,.31f);
    for(int i=0;i<frames;++i) {
        motorRate+=.00027f*(rateTarget-motorRate);
        load+=.0006f*(loadTarget-load);
        skidLevel+=.0007f*(skidTarget-skidLevel);
        windLevel+=.00045f*(windTarget-windLevel);
        jetLevel+=.0015f*(jetTarget-jetLevel);
        motorLevel+=.0015f*(running-motorLevel);
        float engine=engines[playingMotor].next(motorRate);
        if(motorBlend<1.f) {
            engine=std::lerp(engines[fadingMotor].next(motorRate),engine,motorBlend);
            motorBlend=std::min(1.f,motorBlend+1.f/1440.f);
        }
        const float combustion=(playingMotor==Eight?v8Load:engineLoad).next(.65f+motorRate*.48f);
        const float motor=(engine*(.28f+.24f*load)+combustion*.21f*load)*motorLevel;
        rollingRate+=.0006f*(rollRateTarget-rollingRate);
        reverseLevel+=.001f*(reverseGain-reverseLevel);
        float wheels=0.f;
        constexpr float roadGain[]{.16f,.31f,.23f};
        for(size_t k=0;k<rolling.size();++k) {
            rollLevel[k]+=.00065f*(rollGains[k]-rollLevel[k]);
            if(rollLevel[k]>.0001f) wheels+=rolling[k].next(rollingRate)*rollLevel[k]*roadGain[k];
        }
        const float gearbox=shift.next()*shiftGain*.46f
                           +reverse.next(.6f+reverseLevel*.8f)*reverseLevel*.24f;
        const float movement=wheels+gearbox+tires.next(.92f+.22f*skidLevel)*skidLevel*.43f
                            +wind.next(.83f+.64f*windLevel)*windLevel*.20f
                            +boost.next()*jetLevel*.29f;
        rainLevel+=.0004f*(rainTarget-rainLevel);
        const float weather=rainLevel>.0001f?rainRoof.next()*rainLevel*.35f:0.f;
        crowdLevel+=.0002f*(crowdTarget-crowdLevel);
        const float spectators=crowdLevel>.0001f?applause.next()*crowdLevel*.30f:0.f;
        float impacts=thud.next()*.45f+explosion.next()*blastGain*.88f;
        for(size_t k=0;k<contactClips.size();++k) {
            if(contactGain[k]>0.f) {
                impacts+=contactClips[k].next()*contactGain[k]*.75f;
                if(contactClips[k].cursor>=contactClips[k].pcm.size()) contactGain[k]=0.f;
            }
        }
        float instruction=0.f;
        if(speaking) {
            auto& clip=*voice[speaking];
            if(clip.cursor>=clip.pcm.size()) {
                playVoice(following);
                following=0;
            }
            if(speaking) instruction=voice[speaking]->next()*.85f;
        }
        const float duck=speaking ? .52f : 1.f;
        // Fast attack leaves the first syllable clear. Recover more slowly across
        // short gaps between a distance and its instruction.
        musicDuck+=speaking?.006f*(.14f-musicDuck):.00010f*(1.f-musicDuck);
        samples[i]=std::clamp(samples[i]*musicDuck+(motor+movement+weather+spectators)*duck+impacts+instruction,-.95f,.95f);
    }
}
} // namespace fz
