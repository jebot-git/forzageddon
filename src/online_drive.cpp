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
    attempted=missingEndpoint=false;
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
void OnlineDrive::recordDraws(int drawn){peakDrawn=std::max(peakDrawn,drawn);}
std::string OnlineDrive::summary() const {
    if(!attempted)return {};
    return "Online | "+status()+" | peak other members "+std::to_string(peakPeers)+
           " | peak visible peers "+std::to_string(peakVisible)+" | peak ghost cars drawn "+std::to_string(peakDrawn);
}
void OnlineDrive::update(Game& g,bool driving) {
    if(!attempted){g.onlineCars.clear();g.onlineStatus.clear();return;}
    const bool visible=driving && g.mode==Mode::Roam && !g.panelOpen() && !g.eventPanelOpen();
    if(!missingEndpoint) {
        if(visible) {
            const auto& c=g.car;
            client.update({c.x,c.y,c.z,c.yaw,c.pitch,c.roll,c.modelIndex,int(g.paint),int(c.setup),g.bodyKit});
        } else client.hide();
    }
    const auto state=client.state();
    if(state==OnlineState::Online && visible)g.onlineCars=client.drivers();
    else g.onlineCars.clear();
    switch(state) {
    case OnlineState::Online: {
        const auto members=client.memberCount(),peers=members?members-1:0;
        peakPeers=std::max(peakPeers,peers);peakVisible=std::max(peakVisible,g.onlineCars.size());
        g.onlineStatus="ONLINE  /  "+std::to_string(peers)+(peers==1?" OTHER DRIVER":" OTHER DRIVERS");
        break;
    }
    case OnlineState::Connecting: g.onlineStatus="CONNECTING TO FREE ROAM";break;
    case OnlineState::Rejected: g.onlineStatus="ONLINE SESSION REJECTED";break;
    case OnlineState::Disconnected: g.onlineStatus="RECONNECTING TO FREE ROAM";break;
    default: g.onlineStatus=missingEndpoint?"ONLINE SERVICE NOT CONFIGURED":"ONLINE UNAVAILABLE";break;
    }
}
}
