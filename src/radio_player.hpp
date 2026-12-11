#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <thread>
#include <string_view>

#include "radio_region.hpp"

namespace fz {
class RadioPlayer {
public:
    explicit RadioPlayer(const std::filesystem::path& assets);
    ~RadioPlayer();
    RadioPlayer(const RadioPlayer&)=delete;
    RadioPlayer& operator=(const RadioPlayer&)=delete;

    void select(int station) noexcept;
    std::string_view trackTitle(int station) const noexcept;
    // Adds radio to a 48 kHz mono output buffer. Only the device callback calls this.
    void mix(float* mono,int frames,float volume) noexcept;

private:
    static constexpr std::uint32_t blockFrames=512, blockCount=16;
    using Tag=std::uint32_t;
    struct Block {
        std::array<float,blockFrames> samples;
        Tag tag{};
    };
    void decode(const std::filesystem::path& assets);
    bool take(Tag tag,bool discardOld,float& sample) noexcept;

    std::array<Block,blockCount> queue;
    std::atomic<Tag> requested{};
    std::array<std::atomic<unsigned>,static_cast<unsigned>(RadioRegion::Count)> titles{};
    // Only the producer writes published and only the callback writes consumed.
    std::atomic<std::uint32_t> published{},consumed{};
    std::uint32_t readBlock{},readOffset{};
    Tag playing{};
    float gain{},lastSample{};
    std::thread worker;
};
}
