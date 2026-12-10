#include "headset_capture.hpp"
#ifdef __SWITCH__
#include "diagnostics.hpp"
#include <switch.h>
#include <opus.h>
#include <malloc.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cstdio>
#endif

namespace uu {
#ifdef __SWITCH__
struct HeadsetCapture::Impl {
    static constexpr size_t bufferBytes=0x1000;
    static constexpr int rate=48000, frameSamples=960; // 20 ms
    std::array<AudioInBuffer,3> buffers{};
    std::array<int16_t,frameSamples*2> frame{};
    size_t used=0;
    int channels=2, peak=0;
    OpusEncoder *encoder=nullptr;
    bool initialized=false, started=false;
    bool controlInitialized=false,inputForced=false;
    uint64_t &routeRevision;
    std::chrono::steady_clock::time_point lastBuffer=std::chrono::steady_clock::now();

    explicit Impl(uint64_t &revision):routeRevision(revision){}

    ~Impl(){
        if(started)audinStopAudioIn();
        if(initialized)audinExit();
        if(inputForced){
            const Result rc=audctlSetInputTargetForceEnabled(false);
            if(R_FAILED(rc)){
                char line[96];std::snprintf(line,sizeof line,"microphone-input-release-rc-%u",unsigned(rc));
                diagnostic(line);
            }else{
                ++routeRevision;
                diagnostic("microphone-input-force-released");
            }
        }
        if(controlInitialized)audctlExit();
        for(auto &b:buffers)std::free(b.buffer);
        if(encoder)opus_encoder_destroy(encoder);
    }

    bool configure(bool forceInput){
        if(forceInput){
            Result rc=audctlInitialize();
            if(R_FAILED(rc)){diagnostic(("microphone-input-control-rc-"+std::to_string(rc)).c_str());return false;}
            controlInitialized=true;
            rc=audctlSetInputTargetForceEnabled(true);
            if(R_FAILED(rc)){diagnostic(("microphone-input-force-rc-"+std::to_string(rc)).c_str());return false;}
            inputForced=true;
            ++routeRevision;
            diagnostic("microphone-input-force-enabled");
        }
        const Result init=audinInitialize();
        if(R_FAILED(init)){diagnostic(("microphone-audin-initialize-rc-"+std::to_string(init)).c_str());return false;}
        initialized=true;
        const auto count=audinGetChannelCount();
        if(audinGetSampleRate()!=rate || audinGetPcmFormat()!=PcmFormat_Int16 || (count!=1 && count!=2)){
            diagnostic(("microphone-audin-unsupported-format-"+std::to_string(audinGetSampleRate())+
                        "-channels-"+std::to_string(count)+"-pcm-"+std::to_string(int(audinGetPcmFormat()))).c_str());
            return false;
        }
        channels=int(count);
        int result=0;
        // Stereo output matches the Opus/48000/2 SDP; duplicate a mono source.
        encoder=opus_encoder_create(rate,2,OPUS_APPLICATION_VOIP,&result);
        if(!encoder || result!=OPUS_OK)return false;
        opus_encoder_ctl(encoder,OPUS_SET_BITRATE(32000));
        opus_encoder_ctl(encoder,OPUS_SET_COMPLEXITY(3));
        opus_encoder_ctl(encoder,OPUS_SET_DTX(1));
        for(auto &b:buffers){
            b.buffer=memalign(0x1000,bufferBytes);
            if(!b.buffer)return false;
            std::memset(b.buffer,0,bufferBytes);
            b.buffer_size=b.data_size=bufferBytes;
            const Result append=audinAppendAudioInBuffer(&b);
            if(R_FAILED(append)){diagnostic(("microphone-audin-append-rc-"+std::to_string(append)).c_str());return false;}
        }
        const Result start=audinStartAudioIn();
        started=R_SUCCEEDED(start);
        if(!started)diagnostic(("microphone-audin-start-rc-"+std::to_string(start)).c_str());
        lastBuffer=std::chrono::steady_clock::now();
        return started;
    }

    bool pump(const Send &send){
        for(size_t i=0;i<buffers.size();++i){
            AudioInBuffer *done=nullptr;u32 count=0;
            const Result released=audinGetReleasedAudioInBuffer(&done,&count);
            if(R_FAILED(released)){
                diagnostic(("microphone-audin-read-rc-"+std::to_string(released)).c_str());
                return false;
            }
            if(!count)break;
            auto b=std::find_if(buffers.begin(),buffers.end(),[&](const auto &sample){return &sample==done;});
            if(b==buffers.end()){
                diagnostic("microphone-audin-unknown-buffer");
                return false;
            }
            lastBuffer=std::chrono::steady_clock::now();
            const auto *p=static_cast<const int16_t *>(b->buffer);
            const size_t samples=std::min<uint64_t>(b->data_size,bufferBytes)/sizeof(int16_t);
            int level=0;
            for(size_t n=0;n+size_t(channels)<=samples;n+=channels){
                const int16_t left=p[n],right=channels==2?p[n+1]:left;
                level=std::max({level,std::abs(int(left)),std::abs(int(right))});
                frame[used++]=left;frame[used++]=right;
                if(used==frame.size()){
                    std::array<uint8_t,1024> packet{};
                    const int bytes=opus_encode(encoder,frame.data(),frameSamples,packet.data(),packet.size());
                    used=0;
                    // libopus can omit packets of at most two bytes in DTX.
                    // Still signal a frame to the caller so RTP time advances.
                    if(bytes<0 || !send(packet.data(),bytes<=2?0:size_t(bytes)))return false;
                }
            }
            peak=std::min(100,int((level*100u)/32767u));
            b->data_size=bufferBytes;
            const Result queued=audinAppendAudioInBuffer(&*b);
            if(R_FAILED(queued)){
                diagnostic(("microphone-audin-requeue-rc-"+std::to_string(queued)).c_str());
                return false;
            }
        }
        if(std::chrono::steady_clock::now()-lastBuffer>=std::chrono::seconds(2)){
            diagnostic("microphone-audin-buffer-timeout");
            return false;
        }
        return true;
    }
};
#else
struct HeadsetCapture::Impl {};
#endif

HeadsetCapture::HeadsetCapture()=default;
HeadsetCapture::~HeadsetCapture()=default;
bool HeadsetCapture::available() noexcept {
#ifdef __SWITCH__
    return true;
#else
    return false;
#endif
}
bool HeadsetCapture::start(){
#ifdef __SWITCH__
    stop();
    auto next=std::make_unique<Impl>(routeRevision_);
    if(!next->configure(inputForced_))return false;
    impl_=std::move(next);return true;
#else
    return false;
#endif
}
void HeadsetCapture::stop() noexcept {impl_.reset();}
bool HeadsetCapture::setInputForced(bool enabled){
    if(inputForced_==enabled)return true;
    inputForced_=enabled;
    if(!impl_)return true;
    // Refresh only local capture when switching automatic/manual output.
    // Keep the negotiated host track and its RTP clock alive.
    stop();
    try{return start();}catch(...){return false;}
}
bool HeadsetCapture::pump(const Send &send){
#ifdef __SWITCH__
    return impl_ && impl_->pump(send);
#else
    (void)send;return false;
#endif
}
int HeadsetCapture::level() const noexcept {
#ifdef __SWITCH__
    return impl_?impl_->peak:0;
#else
    return 0;
#endif
}
}
