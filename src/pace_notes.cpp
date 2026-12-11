#include "pace_notes.hpp"
#include "game.hpp"
#include "region.hpp"
#include <algorithm>
#include <cmath>
#include <span>
#include <string_view>

namespace fz {
namespace {
constexpr float interval=5.f;
float distance(RoadPoint a,RoadPoint b) { return std::hypot(a.x-b.x,a.z-b.z); }
RoadPoint interpolate(RoadPoint a,RoadPoint b,float t) {
    return {std::lerp(a.x,b.x,t),std::lerp(a.z,b.z,t)};
}
PaceVoice turn(float angle) {
    const float severity=std::abs(angle);
    const int grade=severity>2.12f ? 3 : severity>1.28f ? 2 : severity>.66f ? 1 : 0;
    return PaceVoice(int(angle>0.f ? PaceVoice::Right5 : PaceVoice::Left5)+grade);
}

struct JunctionCall {RoadPoint junction; PaceVoice voice;};

// Junction numbers refer to the organizer's tulip diagrams. OSM node IDs
// locate the diagrams on the matching in-game road, independent of mileage
// lost at the ends of the historic stages.
constexpr JunctionCall pantperthog2007[]{
    {{2672.4f,-3395.3f},PaceVoice::HairpinJunctionLeft}, // #3, node 2444122883
    {{1642.9f,-3277.2f},PaceVoice::KeepLeft},            // #4, node 2444111956
    {{1412.9f,-3136.8f},PaceVoice::JunctionLeft},        // #5, node 2444112005
    {{1497.3f,-3721.0f},PaceVoice::DropLeft},            // #6, node 2444111794
    {{655.2f,-3455.5f},PaceVoice::JunctionLeft},         // #7, node 2444111911
};
constexpr JunctionCall dyfi1998[]{
    {{4787.3f,-2639.6f},PaceVoice::JunctionRight},       // #3, node 2443322596
    {{5428.2f,-2005.4f},PaceVoice::JunctionRight},       // #4, node 1373741657
    {{6204.9f,-1326.5f},PaceVoice::JunctionStraight},    // #5, node 2443322711
    {{6425.7f,-1034.7f},PaceVoice::KeepRight},           // #6, node 2443322725
};

constexpr JunctionCall dyfi2007[]{
    {{7232.2f,-2536.0f},PaceVoice::HairpinRightDrop},  // #10, node 1744548300
    {{6676.1f,-1523.5f},PaceVoice::JunctionRight},     // #11, node 1744548626
};
std::span<const JunctionCall> junctionCalls(std::string_view stage) {
    if(stage=="Pantperthog 2007 Section") return pantperthog2007;
    if(stage=="Dyfi Main 1998 Section") return dyfi1998;
    if(stage=="Dyfi Main 2007 Section") return dyfi2007;
    return {};
}

// Metres from the first source road node, measured on the full-scale in-game
// centreline. These features move with the imported road when a venue moves.
struct DistanceCall {float metres; PaceVoice voice;};
std::span<const DistanceCall> sectionCalls(std::string_view stage) {
    using enum PaceVoice;
    static constexpr DistanceCall greatOrme[]{{1366.6f,KeepRight}};
    static constexpr DistanceCall mydroilyn[]{
        {1144.2f,JunctionLeft},{3048.5f,JunctionStraight},{4164.6f,KeepRight}};
    static constexpr DistanceCall nantYMoch[]{{1477.f,JunctionStraight},{2298.1f,OntoDam}};
    static constexpr DistanceCall yDiafol[]{{1975.3f,KeepRight},{3206.2f,Bridge}};
    if(stage=="Great Orme 2011 Section") return greatOrme;
    if(stage=="Mydroilyn 2025 Section") return mydroilyn;
    if(stage=="Nant y Moch 2025 Section") return nantYMoch;
    if(stage=="Y Diafol 2025 Section") return yDiafol;
    return {};
}

}

void PaceNotes::reset(const Game& game) {
    run=game.runSerial();
    next=0;
    availableAt=0.f;
    intro=false;
    line.clear(); notes.clear(); anchors.clear();

    const auto& site=raceSites()[game.activeRaceSite()];
    const auto& path=site.regionIndex>=0 ? regionRoutes()[site.regionIndex].path : roads().back().points;
    if(path.size()<2) return;
    line.push_back({path.front(),0});
    float travelled=0.f,nextSample=interval;
    const auto recorded=junctionCalls(site.name);
    std::vector<Note> verified;
    for(size_t i=1;i<path.size();++i) {
        const float span=distance(path[i-1],path[i]);
        if(span<=.001f) continue;
        for(;nextSample<travelled+span;nextSample+=interval)
            line.push_back({interpolate(path[i-1],path[i],(nextSample-travelled)/span),nextSample});
        travelled+=span;
        for(const auto& marker:recorded)
            if(distance(path[i],marker.junction)<.05f) verified.push_back({travelled,marker.voice});
    }
    line.push_back({path.back(),travelled});

    // Match course gates in order so nearby branches of a switchback cannot
    // advance the callout cursor across the rest of the stage.
    const bool regional=site.regionIndex>=0;
    const auto match=[&](RoadPoint point,size_t first,size_t last) {
        float nearest=1.e20f;
        size_t best=first;
        for(size_t i=first;i<=last;++i) {
            const float gap=distance(line[i].point,point);
            if(gap<nearest) {nearest=gap;best=i;}
        }
        return best;
    };
    anchors.push_back(regional ? 0 : match({site.start.x,site.start.z},0,line.size()-1));
    for(auto gate:game.gates())
        anchors.push_back(match({gate.x,gate.z},anchors.back(),line.size()-1));
    if(anchors.size()<2) return;

    const float finish=line[anchors.back()].metres;
    for(const auto& call:sectionCalls(site.name))
        if(call.metres<finish) verified.push_back({call.metres,call.voice});
    float strongest=0.f, apex=0.f, lastCurved=0.f;
    const auto flush=[&] {
        if(std::abs(strongest)>.24f && apex<finish-9.f &&
           std::none_of(verified.begin(),verified.end(),[&](const Note& call) {
               return std::abs(call.metres-apex)<32.f;
           }))
            notes.push_back({apex,turn(strongest)});
        strongest=0.f;
    };
    for(size_t i=std::max(size_t(2),anchors.front());i+2<line.size() && i<=anchors.back();++i) {
        const auto a=line[i-2].point,b=line[i].point,c=line[i+2].point;
        const float ux=b.x-a.x,uz=b.z-a.z,vx=c.x-b.x,vz=c.z-b.z;
        const float angle=std::atan2(uz*vx-ux*vz,ux*vx+uz*vz);
        if(std::abs(angle)<=.24f) continue;
        // A brief flat spot between OSM vertices can split one continuous
        // bend across overlapping 20 m samples. Retain its strongest grade.
        if(angle*strongest<0.f || line[i].metres-lastCurved>15.f) flush();
        lastCurved=line[i].metres;
        if(std::abs(angle)>std::abs(strongest)) {
            strongest=angle;
            apex=lastCurved;
        }
    }
    flush();
    notes.insert(notes.end(),verified.begin(),verified.end());
    std::sort(notes.begin(),notes.end(),[](const Note& a,const Note& b) {return a.metres<b.metres;});
    notes.push_back({finish,PaceVoice::Finish});
}

PaceCall PaceNotes::update(const Game& game) {
    if(game.mode!=Mode::Rally || game.activeRaceSite()<0 || game.finished) return {};
    if(run!=game.runSerial()) reset(game);
    if(!intro) {
        intro=true;
        availableAt=game.worldTime+durations[size_t(PaceVoice::Ready)]+.22f;
        return {PaceVoice::None,PaceVoice::Ready};
    }
    if(notes.empty() || game.worldTime<availableAt || next>=notes.size()) return {};

    const auto leg=std::min(size_t(game.checkpoint),anchors.size()-2);
    const size_t from=anchors[leg]>2 ? anchors[leg]-2 : 0;
    const size_t to=std::min(line.size()-1,anchors[leg+1]+2);
    const RoadPoint car{game.car.x,game.car.z};
    float nearest=1.e20f,progress=line[from].metres;
    for(size_t i=from;i<to;++i) {
        const auto a=line[i].point,b=line[i+1].point;
        const float dx=b.x-a.x,dz=b.z-a.z;
        const float t=std::clamp(((car.x-a.x)*dx+(car.z-a.z)*dz)/std::max(.001f,dx*dx+dz*dz),0.f,1.f);
        const float gap=distance(interpolate(a,b,t),car);
        if(gap<nearest) {
            nearest=gap;
            progress=std::lerp(line[i].metres,line[i+1].metres,t);
        }
    }
    if(nearest>34.f) return {};
    const float speed=std::hypot(game.car.vx,game.car.vz);
    while(next<notes.size()) {
        const auto& cue=notes[next];
        // After the introduction or a previous call, a shallow bend may no
        // longer allow its spoken instruction to finish before turn-in.
        const bool shallow=cue.voice==PaceVoice::Left5 || cue.voice==PaceVoice::Right5;
        const float minimumLead=shallow?speed*(durations[size_t(cue.voice)]+.35f):0.f;
        if(cue.metres-progress>=minimumLead) break;
        ++next;
    }
    if(next==notes.size()) return {};
    const float ahead=notes[next].metres-progress;
    const auto note=notes[next].voice;
    const float speech=durations[size_t(note)];
    const bool priority=note>=PaceVoice::JunctionLeft || note==PaceVoice::HairpinLeft ||
                        note==PaceVoice::HairpinRight || note==PaceVoice::Left1 || note==PaceVoice::Right1;
    const float reaction=priority?2.8f:1.8f;
    const float lead=std::max(22.f,speed*(speech+durations[size_t(PaceVoice::Hundred)]+reaction));
    if(ahead>lead) return {};
    auto prefix=ahead>=78.f ? PaceVoice::Hundred : ahead>=38.f ? PaceVoice::Fifty :
                      ahead>=16.f ? PaceVoice::Twenty : PaceVoice::None;
    // Give the driver the turn immediately when close to it or the next bend.
    const float fullCall=speech+durations[size_t(prefix)];
    const bool linked=next+1<notes.size() && notes[next+1].metres-notes[next].metres<speed*(fullCall+.4f);
    if(linked || ahead<speed*(fullCall+1.f) || ahead>135.f) prefix=PaceVoice::None;
    availableAt=game.worldTime+speech+durations[size_t(prefix)]+.22f;
    ++next;
    return {prefix,note};
}
}
