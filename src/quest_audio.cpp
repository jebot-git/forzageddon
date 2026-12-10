#include "quest_audio.hpp"
#include <cmath>

namespace fz {
QuestAudio::QuestAudio() {
    AAudioStreamBuilder* builder{};
    if (AAudio_createStreamBuilder(&builder)!=AAUDIO_OK) return;
    AAudioStreamBuilder_setDirection(builder,AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setFormat(builder,AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setSampleRate(builder,48000);
    AAudioStreamBuilder_setChannelCount(builder,1);
    AAudioStreamBuilder_setPerformanceMode(builder,AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(builder,callback,this);
    AAudioStreamBuilder_openStream(builder,&stream);
    AAudioStreamBuilder_delete(builder);
}
QuestAudio::~QuestAudio() {
    if (stream) {AAudioStream_requestStop(stream);AAudioStream_close(stream);}
}
aaudio_data_callback_result_t QuestAudio::callback(AAudioStream*,void* user,void* data,int32_t frames) {
    static_cast<QuestAudio*>(user)->synth.render(static_cast<float*>(data),frames);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
void QuestAudio::update(const Game& g,const Controls& input,bool focused) {
    if (!stream) return;
    synth.update(g.car.rpm,std::hypot(g.car.vx,g.car.vz),input.throttle,g.car.wheelspin,g.nitro.active,g.mayhem.score.crashes,g.mayhem.score.kills,engineCylinders(g.car.tune,g.car.modelIndex));
    if (focused && !playing) playing=AAudioStream_requestStart(stream)==AAUDIO_OK;
    if (!focused && playing) {AAudioStream_requestPause(stream);playing=false;}
}
}
