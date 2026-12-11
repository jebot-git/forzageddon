#include "radio_player.hpp"

#include "audio_format.hpp"

#include <algorithm>
#include <chrono>
#include <limits>
#include <optional>
#include <stdexcept>

namespace fz {
namespace {
constexpr std::uint32_t stationMask=7;
constexpr auto stopping=std::numeric_limits<std::uint32_t>::max();
struct TrackInfo { const char* file; const char* title; };
constexpr TrackInfo tracks[]{
#include "radio_tracks.inc"
};
constexpr std::size_t trackCount=2,stationCount=std::size(tracks)/trackCount;
static_assert(std::size(tracks)==static_cast<unsigned>(RadioRegion::Count)*trackCount && stationCount<stationMask);
static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

struct Playlist {
    std::optional<iron::audio::OpusScore> score;
    std::size_t nextTrack{};
    unsigned attack{};

    bool sample(const std::filesystem::path& directory,std::size_t station,
                std::atomic<unsigned>& title,float& value) {
        if(!score) {
            for(std::size_t attempt=0;attempt<trackCount;++attempt) {
                const auto number=nextTrack;
                nextTrack=(nextTrack+1)%trackCount;
                try {
                    score.emplace(directory/tracks[station*trackCount+number].file);
                } catch(const std::runtime_error&) {
                    continue;
                }
                title.store(unsigned(number),std::memory_order_relaxed);
                attack=0;
                break;
            }
            if(!score) return false;
        }
        float stereo[2]{};
        // mixFrame writes the final audible frame before signalling the end.
        if(!score->mixFrame(stereo)) score.reset();
        value=(stereo[0]+stereo[1])*.5f;
        constexpr unsigned attackFrames=384;
        if(attack<attackFrames) value*=float(++attack)/attackFrames;
        return true;
    }
};
}

RadioPlayer::RadioPlayer(const std::filesystem::path& assets):
    worker([this,assets] { decode(assets); }) {}

RadioPlayer::~RadioPlayer() {
    requested.store(stopping,std::memory_order_release);
    requested.notify_one();
    worker.join();
}

void RadioPlayer::select(int station) noexcept {
    const Tag channel=station>=0 && station<int(stationCount)?Tag(station+1):0;
    Tag old=requested.load(std::memory_order_relaxed);
    while((old&stationMask)!=channel) {
        const Tag next=((old+stationMask+1)&~stationMask)|channel;
        if(requested.compare_exchange_weak(old,next,std::memory_order_release,std::memory_order_relaxed)) {
            requested.notify_one();
            return;
        }
    }
}

std::string_view RadioPlayer::trackTitle(int station) const noexcept {
    if(station<0 || station>=int(stationCount)) return {};
    return tracks[station*trackCount+titles[station].load(std::memory_order_relaxed)].title;
}

void RadioPlayer::decode(const std::filesystem::path& assets) {
    using namespace std::chrono_literals;
    const auto directory=assets/"radio";
    // Each station holds just its decoder, small PCM window and playlist cursor.
    // Leaving one station pauses it at the end of the short prefetch window.
    std::array<Playlist,stationCount> playlists;
    std::uint32_t write=0;
    for(;;) {
        const auto tag=requested.load(std::memory_order_acquire);
        if(tag==stopping) return;
        const auto channel=tag&stationMask;
        if(!channel) {
            requested.wait(tag,std::memory_order_acquire);
            continue;
        }
        if(write-consumed.load(std::memory_order_acquire)==blockCount) {
            std::this_thread::sleep_for(3ms);
            continue;
        }
        auto& next=queue[write%blockCount];
        auto& playlist=playlists[channel-1];
        std::size_t count=0;
        while(count<blockFrames && playlist.sample(directory,channel-1,titles[channel-1],next.samples[count]))
            ++count;
        if(!count) {
            // A station with missing or unreadable files stays silent.
            std::this_thread::sleep_for(50ms);
            continue;
        }
        std::fill(next.samples.begin()+count,next.samples.end(),0.f);
        next.tag=tag;
        published.store(++write,std::memory_order_release);
    }
}

bool RadioPlayer::take(Tag tag,bool discardOld,float& sample) noexcept {
    const auto end=readOffset?readBlock+1:published.load(std::memory_order_acquire);
    while(readBlock!=end) {
        const auto& block=queue[readBlock%blockCount];
        if(block.tag==tag) {
            sample=block.samples[readOffset++];
            if(readOffset==blockFrames) {
                readOffset=0;
                consumed.store(++readBlock,std::memory_order_release);
            }
            return true;
        }
        // Keep a newer stream that reached the worker while we finished fading.
        if(!discardOld || requested.load(std::memory_order_relaxed)!=tag) return false;
        readOffset=0;
        consumed.store(++readBlock,std::memory_order_release);
    }
    return false;
}

void RadioPlayer::mix(float* mono,int frames,float volume) noexcept {
    const auto desired=requested.load(std::memory_order_acquire);
    constexpr float release=1.f/960,attack=1.f/1440;
    for(int i=0;i<frames;++i) {
        if(playing!=desired && gain>0.f) {
            float sample;
            if(take(playing,false,sample)) lastSample=sample;
            gain=std::max(0.f,gain-release);
            mono[i]+=lastSample*(gain*volume);
            continue;
        }
        if(!(desired&stationMask)) {
            // Use the entry snapshot: another thread may tune again during this block.
            const auto end=published.load(std::memory_order_acquire);
            if(requested.load(std::memory_order_relaxed)==desired) {
                readBlock=end;
                readOffset=0;
                consumed.store(end,std::memory_order_release);
            }
            playing=desired;
            return;
        }
        float sample;
        if(take(desired,true,sample)) {
            playing=desired;
            lastSample=sample;
            gain=std::min(1.f,gain+attack);
        } else {
            gain=std::max(0.f,gain-release);
        }
        mono[i]+=lastSample*(gain*volume);
    }
}
}
