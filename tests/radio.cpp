#include "radio_player.hpp"
#include "audio_format.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
constexpr int frameCount=480;
using Block=std::array<float,frameCount>;

void require(bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
}

float peak(const Block& block) {
    float result=0.f;
    for(const float s:block) {
        require(std::isfinite(s),"Radio output stays finite");
        result=std::max(result,std::abs(s));
    }
    return result;
}

void verifyScores(const std::filesystem::path& assets) {
    struct Track { const char* file; const char* title; };
    constexpr Track tracks[]{
#include "radio_tracks.inc"
    };
    for(const auto& track:tracks) {
        iron::audio::OpusScore score(assets/"radio"/track.file);
        float loudest=0.f;
        for(std::uint32_t i=0;i<score.frames();++i) {
            float stereo[2]{};
            const bool more=score.mixFrame(stereo);
            if(more!=(i+1<score.frames()) || !std::isfinite(stereo[0]) || !std::isfinite(stereo[1]))
                throw std::runtime_error(std::string("Incomplete MOP1 playback of ")+track.title);
            loudest=std::max(loudest,std::max(std::abs(stereo[0]),std::abs(stereo[1])));
        }
        if(loudest<=.004f) throw std::runtime_error(std::string("Silent MOP1 score: ")+track.title);
    }
}

void bundledStations(const std::filesystem::path& assets) {
    using namespace std::chrono_literals;
    fz::RadioPlayer player(assets);
    constexpr int stations=int(fz::RadioRegion::Count);
    Block output{};
    output.fill(.03125f);
    player.mix(output.data(),output.size(),.5f);
    require(std::all_of(output.begin(),output.end(),[](float s) { return s==.03125f; }),
            "The off station leaves the mix unchanged");
    require(player.trackTitle(-1).empty() && player.trackTitle(stations).empty(),
            "Invalid channels have no track title");
    for(int station=0;station<stations;++station) {
        require(!player.trackTitle(station).empty(),"Every region has a track title");
        // Finish fading the previous stream before evaluating the new source.
        player.select(-1);
        for(int i=0;i<4;++i) {
            output.fill(0.f);
            player.mix(output.data(),output.size(),.5f);
        }
        require(peak(output)==0.f,"Radio fades to silence within the transition");
        player.select(station);
        bool hasMusic=false;
        for(int i=0;i<600 && !hasMusic;++i) {
            std::this_thread::sleep_for(1ms);
            output.fill(0.f);
            player.mix(output.data(),output.size(),.5f);
            hasMusic=peak(output)>.004f;
        }
        require(hasMusic,"Every bundled station streams audible audio");
    }

    // Exercise rapid boundary changes with the consumer running concurrently.
    std::jthread tuning([&] {
        for(int i=0;i<120;++i) {
            player.select(i%stations);
            std::this_thread::sleep_for(1ms);
        }
    });
    for(int i=0;i<144;++i) {
        output.fill(0.f);
        player.mix(output.data(),output.size(),.5f);
        peak(output);
        std::this_thread::sleep_for(1ms);
    }
    tuning.join();
    player.select(-1);
    for(int i=0;i<4;++i) {
        output.fill(0.f);
        player.mix(output.data(),output.size(),.5f);
    }
    require(peak(output)==0.f,"Rapid retunes cannot leave a station audible after turning off");
}

void missingStation(const std::filesystem::path& assets) {
    fz::RadioPlayer player(assets/"no-such-radio-directory");
    player.select(0);
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    Block output{};
    player.mix(output.data(),output.size(),1.f);
    require(peak(output)==0.f,"Unreadable station stays silent");
}
}

int main(int argc,char** argv) {
    if(argc!=2) return 2;
    try {
        verifyScores(argv[1]);
        bundledStations(argv[1]);
        missingStation(argv[1]);
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
