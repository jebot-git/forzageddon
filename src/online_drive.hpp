#pragma once
#include "online_session.hpp"
#include <string>

namespace fz {
class Game;
std::string configuredOnlineEndpoint();

class OnlineDrive {
public:
    void start(std::string endpoint);
    void stop();
    void toggle();
    void update(Game&,bool driving);
    bool enabled() const;
    std::string actionLabel() const;
    std::string status() const;
    void recordDraws(int drawn);
    std::string summary() const;
private:
    OnlineClient client;
    bool attempted{},missingEndpoint{};
    std::size_t peakPeers{},peakVisible{};
    int peakDrawn{};
};
}
