// Standalone Linux developer probe. Build and run commands are in docs/multiplayer-evaluation.md.
#include "loopback_link.hpp"
#include "session.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <string_view>

namespace {
using namespace iron::coop;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

std::vector<uint8_t> snapshot(int tick) {
    Json state{{"tick", tick}, {"actors", Json::array()}};
    for (int id = 0; id < 12; ++id) {
        double t = tick / 60. + id * .9;
        state["actors"].push_back({id, int(5000 * std::sin(t)), int(200 + 15 * std::cos(t)),
            int(6400 * std::cos(t)), int(4000 * std::sin(t * .4)), int(2400 * std::cos(t)),
            int(-3100 * std::sin(t)), tick % 9 - 4, id % 5 - 2, id % 4});
    }
    return Json::to_cbor(state);
}

void run(bool impaired, bool abrupt) {
    constexpr int guests = 3;
    Transport server(true, "127.0.0.1", 0);
    std::array<std::unique_ptr<LoopbackLink>, guests> links;
    std::array<std::unique_ptr<Transport>, guests> clients;
    std::array<ENetPeer*, guests> uplinks{};
    std::array<int, guests> lastTick{-1, -1, -1};
    std::vector<ENetPeer*> peers;
    int inputs = 0, phases = 0, snapshots = 0, connections = 0, disconnects = 0;
    auto connect = [&](int i) {
        clients[i] = std::make_unique<Transport>();
        unsigned port = impaired ? links[i]->port() : server.port();
        uplinks[i] = clients[i]->connect("127.0.0.1:" + std::to_string(port));
    };
    for (int i = 0; i < guests; ++i) {
        if (impaired) links[i] = std::make_unique<LoopbackLink>(server.port());
        connect(i);
    }
    auto poll = [&] {
        for (auto& e : server.poll()) {
            if (e.type == Event::Connected) peers.push_back(e.peer);
            if (e.type == Event::Disconnected) {
                std::erase(peers, e.peer);
                ++disconnects;
            }
            if (e.type == Event::Message && e.channel == 2 && e.message.contains("input")) ++inputs;
        }
        for (int i = 0; i < guests; ++i) {
            if (!clients[i]) continue;
            for (auto& e : clients[i]->poll()) {
                if (e.type == Event::Connected) ++connections;
                if (e.type != Event::Message) continue;
                if (e.channel == 0 && e.message.contains("phase")) ++phases;
                if (e.channel == 1) {
                    int tick = e.message.at("tick");
                    if (tick <= lastTick[i] || e.message.at("actors").size() != 12)
                        throw std::runtime_error("Out-of-order or incomplete state");
                    lastTick[i] = tick;
                    ++snapshots;
                }
            }
        }
    };
    auto await = [&](auto condition, auto timeout, const char* failure) {
        auto end = Clock::now() + timeout;
        while (!condition() && Clock::now() < end) {
            poll();
            std::this_thread::sleep_for(1ms);
        }
        if (!condition()) throw std::runtime_error(failure);
    };
    auto signal = [&](const char* phase) {
        server.broadcastEncoded(peers, Json::to_cbor({{"phase", phase}, {"epoch", 1}}), 0);
        server.flush();
    };
    await([&] { return peers.size() == guests && connections == guests; }, 2s, "Admission timed out");
    const auto before = server.stats();
    size_t minimum = 99999, maximum = 0, sum = 0;
    signal("start");
    const auto start = Clock::now();
    for (int tick = 0; tick < 300; ++tick) {
        if (tick % 2 == 0) {
            for (int i = 0; i < guests; ++i) {
                clients[i]->send(uplinks[i], {{"input", {tick, ((tick + i) % 117) - 58, 204, 0, 0}}}, 2);
                clients[i]->flush();
            }
        }
        if (tick % 3 == 0) {
            auto payload = snapshot(tick);
            minimum = std::min(minimum, payload.size());
            maximum = std::max(maximum, payload.size());
            sum += payload.size();
            server.broadcastEncoded(peers, payload, 1);
            server.flush();
        }
        auto next = start + std::chrono::microseconds((tick + 1) * 1000000 / 60);
        do {
            poll();
            std::this_thread::sleep_for(1ms);
        } while (Clock::now() < next);
    }
    signal("finish");
    await([&] { return phases == 6 && snapshots >= (impaired ? 285 : 300) && inputs >= (impaired ? 427 : 450); },
          2s, "Traffic or phase delivery timed out");
    auto after = server.stats();
    auto diff = [&](const char* key) { return after[key].get<uint64_t>() - before[key].get<uint64_t>(); };
    std::cout << "snapshots=" << snapshots << "/300 inputs=" << inputs << "/450 phases=" << phases
              << "/6 snapshot_bytes_min/mean/max=" << minimum << '/' << sum / 100. << '/' << maximum
              << " server_tx/rx_bytes=" << diff("sent_bytes") << '/' << diff("received_bytes")
              << " server_tx/rx_datagrams=" << diff("sent_packets") << '/' << diff("received_packets")
              << " queue_drops=" << diff("dropped_snapshots") << '\n';
    enet_peer_disconnect(uplinks.back(), 0);
    clients.back()->flush();
    await([&] { return disconnects == 1; }, 2s, "Graceful disconnect timed out");
    connect(guests - 1);
    await([&] { return peers.size() == guests && connections == guests + 1; }, 2s, "Reconnect timed out");
    std::cout << "Graceful disconnect and a fresh connection succeeded.\n";
    if (abrupt) {
        clients.back().reset();
        const auto lost = Clock::now();
        auto next = lost;
        await([&] {
            if (disconnects == 2) return true;
            if (Clock::now() >= next) {
                server.send(peers.back(), {{"time", 1}}, 1);
                server.flush();
                next += 50ms;
            }
            return false;
        }, 14s, "Silent socket loss exceeded the probe deadline");
        std::cout << "Silent disconnect observed after " << std::chrono::duration<double>(Clock::now() - lost).count() << " s.\n";
    }
}
}

int main(int argc, char** argv) {
    bool impaired = false, abrupt = false;
    for (int i = 1; i < argc; ++i) {
        std::string_view flag(argv[i]);
        if (flag == "--impaired") impaired = true;
        else if (flag == "--abrupt") abrupt = true;
        else { std::cerr << "Usage: probe [--impaired] [--abrupt]\n"; return 2; }
    }
    try { run(impaired, abrupt); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
