#pragma once
#include "engine_sound.hpp"
#include "game.hpp"
#include <aaudio/AAudio.h>

namespace fz {
class QuestAudio {
public:
    QuestAudio();
    ~QuestAudio();
    void update(const Game&,const Controls&,bool focused);
    QuestAudio(const QuestAudio&)=delete;
    QuestAudio& operator=(const QuestAudio&)=delete;
private:
    EngineSound synth;
    AAudioStream* stream{};
    bool playing{};
    static aaudio_data_callback_result_t callback(AAudioStream*,void*,void*,int32_t);
};
}
