#pragma once

#include <array>
#include <vector>
#include "world.hpp"

namespace fz {
class Game;

// Values index the matching PCM clips. A call may have a distance prefix.
enum class PaceVoice { None, Ready, Left5, Left3, Left1, HairpinLeft,
                      Right5, Right3, Right1, HairpinRight, Finish,
                      Twenty, Fifty, Hundred, JunctionLeft, JunctionRight, HairpinJunctionLeft,
                      KeepLeft, KeepRight, JunctionStraight, DropLeft, HairpinRightDrop, OntoDam, Bridge, Count };

inline constexpr std::array<const char*,int(PaceVoice::Count)-1> paceClipNames{
        "ready","left_5","left_3","left_1","hairpin_left","right_5","right_3","right_1",
        "hairpin_right","finish","twenty","fifty","hundred","junction_left","junction_right",
        "hairpin_junction_left","keep_left","keep_right","junction_straight","drop_left","hairpin_right_drop","onto_dam","bridge"};

struct PaceCall {
    PaceVoice distance{}, note{};
};

class PaceNotes {
public:
    void setDuration(PaceVoice voice,float seconds) { durations[size_t(voice)]=seconds; }
    PaceCall update(const Game&);
private:
    struct Note { float metres; PaceVoice voice; };
    struct Sample { RoadPoint point; float metres; };
    void reset(const Game&);
    std::vector<Sample> line;
    std::vector<Note> notes;
    std::vector<size_t> anchors;
    unsigned run{};
    size_t next{};
    std::array<float,size_t(PaceVoice::Count)> durations{};
    float availableAt{};
    bool intro{};
};
}
