#pragma once

#include "online_types.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace fz {
inline constexpr unsigned onlineProtocolVersion = 4;
inline constexpr unsigned onlineCapacity = 8;
inline constexpr std::uint16_t onlineDefaultPort = 29597;
std::string_view onlineContentId();

enum class OnlineState { Offline, Connecting, Online, Disconnected, Rejected };

// One background owner services ENet and resolves DNS outside the render loop.
class OnlineClient {
public:
    OnlineClient();
    ~OnlineClient();
    OnlineClient(const OnlineClient&) = delete;
    OnlineClient& operator=(const OnlineClient&) = delete;
    void connect(std::string endpoint);
    void disconnect();
    void update(const OnlinePose&);
    void hide();
    void joinRace(int course);
    void leaveRace();
    void startRace();
    void raceProgress(int checkpoint,int penaltyMs,bool finished);
    void reportRaceWreck(std::uint32_t attacker);
    void claimRaceRival(int rival,bool drift);
    OnlineRaceState race() const;
    void setIdentity(const DriverIdentity&);
    OnlineState state() const;
    std::string status() const;
    std::vector<OnlineDriver> drivers() const;
    std::size_t memberCount() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// The dedicated process owns membership, Cardiff race sessions and standings.
// A single caller pumps this object; server and client do not require a renderer.
class OnlineServer {
public:
    OnlineServer(const std::string& bind, std::uint16_t port);
    ~OnlineServer();
    OnlineServer(const OnlineServer&) = delete;
    OnlineServer& operator=(const OnlineServer&) = delete;
    void poll();
    std::uint16_t port() const;
    std::size_t memberCount() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
