#ifdef NDEBUG
#undef NDEBUG
#endif
#include "headset_capture.hpp"
#include <switch.h>
#include <opus.h>
#include <cassert>
#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

namespace {
std::vector<std::string> events;
std::vector<AudioInBuffer *> queued;
Result controlError=0,forceError=0,inputError=0,startError=0;
bool inputForced=false,deliver=false;
int16_t sample=16384;
void reset(){
    events.clear();queued.clear();controlError=forceError=inputError=startError=0;
    inputForced=deliver=false;sample=16384;
}
size_t event(const char *value){
    const auto at=std::find(events.begin(),events.end(),value);
    assert(at!=events.end());return size_t(at-events.begin());
}
}
namespace uu {void diagnostic(const char *) noexcept {}}
Result audctlInitialize(){events.push_back("control-open");return controlError;}
void audctlExit(){events.push_back("control-close");}
Result audctlSetInputTargetForceEnabled(bool enabled){
    events.push_back(enabled?"force-on":"force-off");
    if(!forceError)inputForced=enabled;return forceError;
}
Result audinInitialize(){events.push_back("input-open");return inputError;}
void audinExit(){events.push_back("input-close");queued.clear();}
Result audinStartAudioIn(){events.push_back("input-start");return startError;}
Result audinStopAudioIn(){events.push_back("input-stop");return 0;}
u32 audinGetChannelCount(){return 2;}
u32 audinGetSampleRate(){return 48000;}
PcmFormat audinGetPcmFormat(){return PcmFormat_Int16;}
Result audinAppendAudioInBuffer(AudioInBuffer *buffer){queued.push_back(buffer);return 0;}
Result audinGetReleasedAudioInBuffer(AudioInBuffer **out,u32 *count){
    *count=0;*out=nullptr;
    if(deliver){
        assert(!queued.empty());auto *b=queued.front();queued.erase(queued.begin());
        std::fill_n(static_cast<int16_t *>(b->buffer),1920,sample);b->data_size=3840;
        *out=b;*count=1;deliver=false;
    }
    return 0;
}
OpusEncoder *opus_encoder_create(int rate,int channels,int app,int *error){
    assert(rate==48000 && channels==2 && app==OPUS_APPLICATION_VOIP);
    *error=OPUS_OK;return new OpusEncoder;
}
void opus_encoder_destroy(OpusEncoder *encoder){delete encoder;}
int opus_encoder_ctl(OpusEncoder *,int,...){return 0;}
int opus_encode(OpusEncoder *,const int16_t *,int frames,uint8_t *bytes,int maximum){
    assert(frames==960 && maximum>=3);bytes[0]=0;bytes[1]=1;bytes[2]=2;return 3;
}
int main(){
    reset();
    {
        uu::HeadsetCapture capture;
        assert(capture.setInputForced(true) && events.empty()); // setting a preference cannot start recording
        assert(capture.start() && capture.active() && inputForced);
        assert(capture.routeRevision()==1);
        assert(event("force-on")<event("input-open") && event("input-open")<event("input-start"));
        const auto before=events.size();assert(capture.setInputForced(true) && events.size()==before);
        int packets=0;deliver=true;
        assert(capture.pump([&](const uint8_t *,size_t size){assert(size==3);++packets;return true;}));
        assert(packets==1 && capture.level()>=49);
        // Silence is valid capture, not grounds for repeatedly reopening the mic.
        sample=0;deliver=true;
        assert(capture.pump([](const uint8_t *,size_t){return true;}) && capture.level()==0);
        events.clear();assert(capture.setInputForced(false) && capture.active() && !inputForced);
        assert(capture.routeRevision()==2);
        assert(event("input-stop")<event("input-close") && event("input-close")<event("force-off"));
        assert(event("force-off")<event("control-close"));
        assert(std::count(events.begin(),events.end(),"input-start")==1);
        events.clear();capture.stop();
        assert(!capture.active() && std::find(events.begin(),events.end(),"force-off")==events.end());
    }
    reset();
    {
        uu::HeadsetCapture capture;assert(capture.start());
        assert(std::find(events.begin(),events.end(),"control-open")==events.end()); // ordinary headsets use native routing
        assert(capture.setInputForced(true) && inputForced);
        capture.stop();assert(!inputForced && !capture.active());
        assert(capture.start() && inputForced); // desired route survives normal stop/retry
    }
    assert(!inputForced);
    for(int failure=0;failure<4;++failure){
        reset();uu::HeadsetCapture capture;capture.setInputForced(true);
        if(failure==0)controlError=10;
        if(failure==1)forceError=11;
        if(failure==2)inputError=12;
        if(failure==3)startError=13;
        assert(!capture.start() && !capture.active() && !inputForced);
        if(failure>=2)assert(event("force-off")<event("control-close"));
        if(failure==3)assert(event("input-close")<event("force-off"));
    }
    reset();
    {
        uu::HeadsetCapture capture;assert(capture.start());inputError=14;
        assert(!capture.setInputForced(true) && !capture.active() && !inputForced);
        inputError=0;assert(capture.start() && inputForced);
    }
    assert(!inputForced);
    std::cout<<"capture input ownership, route refresh, level, silence and failure cleanup passed\n";
}
