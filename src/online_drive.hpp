#pragma once
#include "online_session.hpp"
#include <string>
#include <optional>

namespace fz {
class Game;
std::string configuredOnlineEndpoint();

class OnlineDrive {
public:
    void start(std::string endpoint);
    void stop();
    void toggle();
    void update(Game&,bool driving);
    bool joinCardiff(Game&,int siteId);
    bool eventInput(Game&,bool confirm,bool dismiss,bool multiplayer);
    bool enabled() const;
    std::string actionLabel() const;
    std::string status() const;
    void recordDraws(int drawn);
    std::string summary() const;
private:
    OnlineClient client;
    std::optional<DriverIdentity> identity;
    bool attempted{},missingEndpoint{};
    std::size_t peakPeers{},peakVisible{};
    int peakDrawn{};
    int sentCheckpoint{},sentPenalty{};
    bool sentFinish{};
    unsigned sentClaims{};
    bool joining{};
    std::uint32_t currentHeat{};
    void updateRace(Game&);
};
}
