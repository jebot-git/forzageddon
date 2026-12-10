#pragma once

namespace fz {
// Independent deformation stages for the four panels. Zero is intact, three
// is fully crushed. Physics, exterior meshes and the cockpit use the same car.
struct Damage {
    int front{}, rear{}, left{}, right{};
    float integrity{1.f};
    bool totalled{}, flooded{};
};
}
