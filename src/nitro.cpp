#include "nitro.hpp"
#include "driving.hpp"
#include "mayhem.hpp"
#include <algorithm>
#include <cmath>

namespace fz {
namespace { constexpr float chainTarget=.30f; }
float Nitro::chainProgress() const { return std::min(1.f,bank/chainTarget); }
void Nitro::interrupt() {
    active=fullStart=false;
    chain=0;
    spent=bank=0;
}
bool Nitro::engage(bool requested,float dt) {
    noticeTime=std::max(0.f,noticeTime-dt);
    if (!requested) exhausted=false;
    if (!requested || exhausted || charge<=0.f) {
        charge=std::min(1.f,charge+bank);
        interrupt();
        return false;
    }
    if (!active) fullStart=charge>=.9999f;
    active=true;
    const float used=std::min(charge,dt*.24f);
    charge-=used;
    spent+=used;
    return true;
}
void Nitro::earn(float amount,const char* label) {
    if (active) bank=std::min(1.f,bank+amount);
    else charge=std::min(1.f,charge+amount);
    if (noticeTime<=.7f) { notice=label; noticeTime=.8f; }
}
void Nitro::update(const Car& car,const Mayhem& world,float oldX,float oldZ,float dt,
                   int takedowns,int wallCrashes,int burnoutPoints) {
    if (wallCrashes) {
        exhausted|=active;
        interrupt();
        charge=std::max(0.f,charge-.22f);
        notice="CRASH / NITRO LOST"; noticeTime=1.6f;
        return;
    }
    const float speed=std::hypot(car.vx,car.vz);
    const float fx=std::sin(car.yaw),fz=std::cos(car.yaw);
    const float forward=car.vx*fx+car.vz*fz,side=car.vx*fz-car.vz*fx;
    if (speed>9 && forward>4 && !car.airborne && std::abs(side)>.23f*speed)
        earn(dt*.15f,"DRIFT");
    if (car.airborne && speed>8) earn(dt*.14f,"AIR TIME");
    if (burnoutPoints>0) earn(std::min(.12f,burnoutPoints*.0007f),"WHEELSPIN");
    bool oncoming=false;
    passed.resize(world.actors.size());
    for (size_t i=0;i<world.actors.size();++i) {
        const auto& a=world.actors[i];
        if (a.kind!=ActorKind::Traffic || !a.active || a.loose || car.airborne || forward<9) continue;
        const float dx=a.x-car.x,dz=a.z-car.z;
        const float ahead=dx*fx+dz*fz,across=std::abs(dx*fz-dz*fx);
        const float before=(a.previousX-oldX)*fx+(a.previousZ-oldZ)*fz;
        if (std::abs(ahead)>12 || across>8) passed[i]=false;
        if (across<2.8f && ahead>0 && ahead<48 && a.vx*fx+a.vz*fz < -2.f)
            oncoming=true;
        if (!passed[i] && before>0 && ahead<=0 && across>1.75f && across<4.4f &&
            std::hypot(a.vx-car.vx,a.vz-car.vz)>7) {
            earn(.20f,"NEAR MISS"); notice="NEAR MISS"; noticeTime=1.3f;
            passed[i]=true;
        }
    }
    if (oncoming) earn(dt*.12f,"ONCOMING");
    if (takedowns) {
        earn(.46f*takedowns,"TAKEDOWN"); notice="TAKEDOWN"; noticeTime=1.4f;
    }
    if (active && charge<=0) {
        if (fullStart && spent>=.999f && bank>=chainTarget) {
            charge=1.f; spent=bank=0; ++chain;
            notice="BURNOUT CHAIN"; noticeTime=1.7f;
        } else {
            exhausted=true;
            charge=bank;
            interrupt();
        }
    }
}
}
