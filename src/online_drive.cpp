#include "online_drive.hpp"
#include "game.hpp"
#include <cstdlib>
#include <algorithm>
#include <iostream>
#include <utility>

#ifndef FZ_ONLINE_ENDPOINT
#define FZ_ONLINE_ENDPOINT ""
#endif

namespace fz {
std::string configuredOnlineEndpoint() {
#ifndef __ANDROID__
    if(const char* overrideEndpoint=std::getenv("FZ_ONLINE_ENDPOINT")) return overrideEndpoint;
#endif
    return FZ_ONLINE_ENDPOINT;
}
void OnlineDrive::start(std::string endpoint) {
    stop();
    attempted=true;
    missingEndpoint=endpoint.empty();
    peakPeers=peakVisible=0;peakDrawn=0;
    if(missingEndpoint)std::clog<<"Online free roam unavailable: no operator endpoint is configured.\n";
    if(!missingEndpoint)client.connect(std::move(endpoint));
}
void OnlineDrive::stop() {
    if(attempted && !missingEndpoint) client.disconnect();
    attempted=missingEndpoint=false;identity.reset();currentHeat=0;joining=false;
}
bool OnlineDrive::enabled() const {
    const auto state=client.state();
    return state==OnlineState::Online || state==OnlineState::Connecting || state==OnlineState::Disconnected;
}
void OnlineDrive::toggle() {
    if(enabled())stop();else start(configuredOnlineEndpoint());
}
std::string OnlineDrive::actionLabel() const {
    switch(client.state()) {
    case OnlineState::Online: return "LEAVE ONLINE";
    case OnlineState::Connecting: case OnlineState::Disconnected: return "CANCEL CONNECTION";
    default: return attempted?"RETRY ONLINE":"JOIN ONLINE";
    }
}
std::string OnlineDrive::status() const {
    if(!attempted)return {};
    if(missingEndpoint)return "Online service is not configured";
    if(client.state()==OnlineState::Online)
        return std::to_string(client.memberCount())+" / "+std::to_string(onlineCapacity)+" drivers in the room";
    return client.status();
}
bool OnlineDrive::joinCardiff(Game& game,int siteId){
    const int course=cardiffCourseForSite(siteId);
    if(client.state()!=OnlineState::Online || game.mode!=Mode::Roam || game.replayPlaying() ||
       game.sharedRace.phase!=OnlineRacePhase::None || course<0)return false;
    joining=true;client.joinRace(course);
    return true;
}
void OnlineDrive::updateRace(Game& g){
    const auto next=client.race();
    if(joining && (!next.notice.empty() || next.phase!=OnlineRacePhase::None)){
        joining=false;
        if(!next.notice.empty()){
            g.careerNotice=next.notice;
            g.careerNoticeTime=5.f;
        }
    }
    const auto request=std::exchange(g.raceRequest,Game::RaceRequest::None);
    if(request==Game::RaceRequest::Leave){
        client.leaveRace();
    } else if(request==Game::RaceRequest::Start)client.startRace();
    if(next.phase!=OnlineRacePhase::None && next.serial!=currentHeat){
        sentCheckpoint=sentPenalty=0;sentFinish=false;sentClaims=0;
    }
    currentHeat=next.serial;
    g.syncCardiff(next);
    if(next.phase!=OnlineRacePhase::Running)return;
    for(int i=0;i<6;++i){
        const unsigned bit=1u<<i;
        if((g.claimedRivals&bit) && !(sentClaims&bit))client.claimRaceRival(i,(g.driftRivals&bit)!=0);
    }
    sentClaims|=g.claimedRivals;
    if(g.wreckedBy)client.reportRaceWreck(std::exchange(g.wreckedBy,0u));
    const int penalty=g.racePenalty*1000;
    while(sentCheckpoint<g.checkpoint) {
        ++sentCheckpoint;
        sentFinish=g.awaitingFinish && sentCheckpoint==g.checkpoint;
        client.raceProgress(sentCheckpoint,penalty,sentFinish);
        sentPenalty=penalty;
    }
    if(!sentFinish && penalty!=sentPenalty){
        client.raceProgress(sentCheckpoint,penalty,false);
        sentPenalty=penalty;
    }
}
bool OnlineDrive::eventInput(Game& game,bool confirm,bool dismiss,bool multiplayer) {
    if(multiplayer && game.offeredRace()>=0 && joinCardiff(game,game.offeredRace()))return true;
    return game.handleEventPanel(confirm,dismiss);
}
void OnlineDrive::recordDraws(int drawn){peakDrawn=std::max(peakDrawn,drawn);}
std::string OnlineDrive::summary() const {
    if(!attempted)return {};
    return "Online | "+status()+" | peak other members "+std::to_string(peakPeers)+
           " | peak visible peers "+std::to_string(peakVisible)+" | peak ghost cars drawn "+std::to_string(peakDrawn);
}
void OnlineDrive::update(Game& g,bool driving) {
    const auto state=client.state();
    g.onlineAvailable=state==OnlineState::Online;
    if(g.onlineAvailable)updateRace(g);
    else if(g.sharedRace.phase!=OnlineRacePhase::None)g.syncCardiff({});
    if(!attempted){if(!g.replayPlaying())g.onlineCars.clear();g.onlineStatus.clear();return;}
    const bool racing=g.sharedRace.phase!=OnlineRacePhase::None;
    const bool visible=!g.replayPlaying() && (racing || (driving && g.mode==Mode::Roam && !g.panelOpen() && !g.eventPanelOpen()));
    if(!missingEndpoint) {
        if(!identity || *identity!=g.driverIdentity()) {
            identity=g.driverIdentity();
            client.setIdentity(*identity);
        }
        if(visible) {
            const auto& c=g.car;
            client.update({c.x,c.y,c.z,c.yaw,c.pitch,c.roll,c.modelIndex,int(g.paint),int(c.setup),g.bodyKit});
        } else client.hide();
    }
    if(state==OnlineState::Online && visible)g.onlineCars=client.drivers();
    else if(!g.replayPlaying())g.onlineCars.clear();
    switch(state) {
    case OnlineState::Online: {
        const auto members=client.memberCount(),peers=members?members-1:0;
        peakPeers=std::max(peakPeers,peers);peakVisible=std::max(peakVisible,g.onlineCars.size());
        g.onlineStatus="ONLINE  /  "+std::to_string(peers)+(peers==1?" OTHER DRIVER":" OTHER DRIVERS");
        if(!g.sharedRace.notice.empty())g.onlineStatus=g.sharedRace.notice;
        break;
    }
    case OnlineState::Connecting: g.onlineStatus="CONNECTING TO FREE ROAM";break;
    case OnlineState::Rejected: g.onlineStatus="ONLINE SESSION REJECTED";break;
    case OnlineState::Disconnected: g.onlineStatus="RECONNECTING TO FREE ROAM";break;
    default: g.onlineStatus=missingEndpoint?"ONLINE SERVICE NOT CONFIGURED":"ONLINE UNAVAILABLE";break;
    }
}
}
