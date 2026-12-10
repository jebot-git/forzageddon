#pragma once

#include "mayhem.hpp"
#include "world.hpp"
#include <array>
#include <string>

namespace fz {
enum class Mode { Roam, Circuit, Rally, Junction };
struct GhostSample { float time, x, y, z, yaw, pitch, roll; };
struct Record { float time{}; std::vector<GhostSample> path; };

class Game {
public:
    Game();
    void start(Mode);
    void recover();
    void step(Controls input, float dt);
    const std::vector<Gate>& gates() const;
    const char* eventName() const;
    const Gate* target() const;
    bool ghostAt(float t, GhostSample&) const;
    bool racing() const { return mode == Mode::Circuit || mode == Mode::Rally; }
    float best() const;

    Car car;
    Mayhem mayhem;
    Mode mode = Mode::Roam;
    float elapsed{}, worldTime{}, boost = 1, crashFlash{};
    int checkpoint{}, resultScore{};
    bool finished{}, boosting{};
    static constexpr float junctionDuration = 45.f;

private:
    std::array<Record,2> records;
    std::vector<GhostSample> recording;
    int junctionBest{};
    Gate startPose() const;
    void positionCar(Gate);
};
bool crossedGate(const Gate&, float width, float x0,float z0,float x1,float z1);
}
