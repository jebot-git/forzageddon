#pragma once

#include "mayhem.hpp"
#include "world.hpp"
#include <array>
#include <string>

namespace fz {
enum class Mode { Roam, Circuit, Rally, Junction };
struct GhostSample {
    float time, x, y, z, yaw, pitch, roll;
    ModelKind body{ModelKind::Car};
    RallySetup setup{RallySetup::Tarmac};
    Damage damage{};
};
struct Record { float time{}; std::vector<GhostSample> path; };

class Game {
public:
    Game();
    void start(Mode);
    void recover();
    // In the paused service menu these are the event, recover and replay buttons.
    void service(bool body,bool setup,bool paint);
    const char* setupName() const;
    const char* bodyName() const;
    const char* paintName() const;
    iron::Vec3 paintColor() const;
    void step(Controls input, float dt);
    const std::vector<Gate>& gates() const;
    const char* eventName() const;
    const Gate* target() const;
    bool ghostAt(float t, GhostSample&) const;
    bool racing() const { return mode == Mode::Circuit || mode == Mode::Rally; }
    float best() const;

    Car car;
    ModelKind body=ModelKind::Car;
    unsigned paint{};
    Mayhem mayhem;
    Mode mode = Mode::Roam;
    float elapsed{}, worldTime{}, boost = 1, crashFlash{};
    int checkpoint{}, resultScore{};
    float jumpDistance{},landingNotice{};
    bool finished{}, boosting{};
    static constexpr float junctionDuration = 45.f;

private:
    std::array<Record,2> records;
    std::vector<GhostSample> recording;
    int junctionBest{};
    float airborneTime{},airDistance{};
    GhostSample captureGhost() const;
    Gate startPose() const;
    void positionCar(Gate);
};
bool crossedGate(const Gate&, float width, float x0,float z0,float x1,float z1);
}
