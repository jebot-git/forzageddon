#pragma once

#include "driving.hpp"
#include <cstdint>
#include <iosfwd>
#include <string>

namespace fz {

enum class CareerEvent { Circuit, Rally, Junction, Urban, Drift };

class Career {
public:
    std::int64_t points{}, takedowns{}, circuits{}, rallies{}, junctions{}, urbanRaces{}, driftRaces{};
    int bestChain{}, bestJumpCm{};

    // Supply cumulative counters for the current attempt, including free drive.
    void beginRun();
    bool observe(int runScore, int runTakedowns, int chain, float landedJumpMetres);
    bool finish(CareerEvent);

    bool carUnlocked(int rosterIndex) const;
    std::string carProgress(int rosterIndex) const;
    bool partUnlocked(TuneItem, int option) const;
    std::string partProgress(TuneItem, int option) const;
    bool kitUnlocked(int option) const;
    std::string kitProgress(int option) const;

    static constexpr int achievementCount = 5;
    const char* achievementName(int index) const;
    bool achievementEarned(int index) const;
    std::string achievementProgress(int index) const;

    void write(std::ostream&) const;
    bool read(std::istream&);

private:
    int seenScore{}, seenTakedowns{};
    bool runFinished{};
};
}
