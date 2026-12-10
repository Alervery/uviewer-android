#ifdef NDEBUG
#undef NDEBUG
#endif
#include "speaker_output.hpp"
#include <switch.h>
#include <cassert>
#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

namespace {
using S=uu::SpeakerOutput::State;
AudioTarget target,physical,forced;
Result initError,readError,setError,forceError,releaseError,physicalError;
Result volumeReadError,volumeWriteError,headphoneReadError,headphoneWriteError,muteError;
int initialized,closed,speakerLevel,headphoneLevel,volumeMinimum,volumeMaximum,volumeReads;
bool speakerMuted,headphoneMuted;
std::vector<AudioTarget> writes,overrides;
std::vector<std::string> events;
int headphoneCap=15;
void reset(){
    target=AudioTarget_Tv;physical=AudioTarget_Headphone;forced=AudioTarget_Invalid;
    initError=readError=setError=forceError=releaseError=physicalError=0;
    volumeReadError=volumeWriteError=headphoneReadError=headphoneWriteError=muteError=0;
    initialized=closed=volumeReads=0;speakerLevel=15;headphoneLevel=7;
    volumeMinimum=0;volumeMaximum=15;headphoneCap=15;
    speakerMuted=headphoneMuted=false;writes.clear();overrides.clear();events.clear();
}
void start(uu::SpeakerOutput &route){route.setStreaming(true);route.setEnabled(true);}
}
namespace uu {void diagnostic(const char *) noexcept {}}
Result audctlInitialize(){++initialized;return initError;}
void audctlExit(){++closed;}
Result audctlGetDefaultTarget(AudioTarget *out){*out=target;return readError;}
Result audctlGetActiveOutputTarget(AudioTarget *out){*out=physical;return physicalError;}
Result audctlSetDefaultTarget(AudioTarget value,uint64_t,uint64_t){
    writes.push_back(value);if(!setError)target=value;return setError;
}
Result audctlSetOutputTarget(AudioTarget value){
    overrides.push_back(value);events.push_back(value==AudioTarget_Invalid?"release":"force");
    const auto error=value==AudioTarget_Invalid?releaseError:forceError;
    if(!error)forced=value;return error;
}
Result audctlGetTargetVolume(s32 *out,AudioTarget device){
    assert(device==AudioTarget_Speaker || device==AudioTarget_Headphone);++volumeReads;
    *out=device==AudioTarget_Speaker?speakerLevel:headphoneLevel;
    return device==AudioTarget_Speaker?volumeReadError:headphoneReadError;
}
Result audctlGetTargetVolumeMin(s32 *out){*out=volumeMinimum;return volumeReadError;}
Result audctlGetTargetVolumeMax(s32 *out){*out=volumeMaximum;return volumeReadError;}
Result audctlSetTargetVolume(AudioTarget device,s32 value){
    assert(value>=volumeMinimum && value<=volumeMaximum);
    if(device==AudioTarget_Speaker){
        events.push_back("speaker-"+std::to_string(value));
        if(!volumeWriteError)speakerLevel=value;return volumeWriteError;
    }
    assert(device==AudioTarget_Headphone);
    events.push_back("headphone-"+std::to_string(value));
    if(!headphoneWriteError)headphoneLevel=std::min(value,headphoneCap);return headphoneWriteError;
}
Result audctlIsTargetMute(bool *out,AudioTarget device){
    assert(device==AudioTarget_Headphone || device==AudioTarget_Speaker);
    *out=device==AudioTarget_Headphone?headphoneMuted:speakerMuted;return muteError;
}
Result audctlSetTargetMute(AudioTarget device,bool muted){
    if(device==AudioTarget_Speaker){
        assert(!muted); // Zero playback must not mute the shared native input path.
        if(!muteError)speakerMuted=muted;
    }else{
        assert(device==AudioTarget_Headphone);
        events.push_back(muted?"headphone-muted":"headphone-unmuted");
        if(!muteError)headphoneMuted=muted;
    }
    return muteError;
}
int main(){
    reset();
    {
        uu::SpeakerOutput route;route.setEnabled(true);
        assert(route.state()==S::Waiting && writes.empty() && initialized==0);
        route.setStreaming(true);
        assert(route.forced() && target==AudioTarget_Speaker && forced==AudioTarget_Speaker);
        route.poll();assert(route.state()==S::Requested && physical==AudioTarget_Headphone);
        assert(headphoneLevel==15 && route.volumeLevel()==15 && route.volumeButtonsAvailable());
        route.setStreaming(true);route.setForeground(true);
        assert(writes.size()==1 && overrides.size()==1);
        route.setForeground(false);
        assert(headphoneLevel==7 && target==AudioTarget_Tv && forced==AudioTarget_Invalid);
        assert(route.state()==S::Waiting && !route.forced());
        route.setForeground(true);assert(route.forced() && headphoneLevel==15);
        route.setStreaming(false);assert(headphoneLevel==7 && !route.forced());
    }
    assert(closed==1);
    reset();
    {
        uu::SpeakerOutput route;headphoneMuted=true;start(route);
        // S=15, H=7 at insert: native bar and speaker both start at 15.
        headphoneLevel=14;route.pollVolumeButtons(20);
        assert(speakerLevel==14 && route.volumeLevel()==14);
        // Skipped polls / native key repeats mirror an absolute value.
        headphoneLevel=0;route.pollVolumeButtons(800);
        assert(speakerLevel==0 && route.playbackVolume(73)==0);
        assert(!speakerMuted && headphoneMuted);
        route.pollVolumeButtons(820);assert(route.volumeLevel()==0);
        headphoneLevel=1;route.pollVolumeButtons(840);
        assert(speakerLevel==1 && route.playbackVolume(73)==73 && route.playbackVolume(0)==0);
        headphoneLevel=2;route.pollVolumeButtons(860);assert(speakerLevel==2);
        speakerLevel=9;route.pollVolumeButtons(880);assert(headphoneLevel==9);
        events.clear();route.setEnabled(false);
        assert(headphoneLevel==7 && headphoneMuted && speakerLevel==9);
        assert(events.size()>=3 && events[0]=="headphone-7" && events[1]=="headphone-muted" && events[2]=="release");
    }
    reset();
    {
        physical=AudioTarget_Speaker;uu::SpeakerOutput route;start(route);
        assert(headphoneLevel==7 && route.volumeButtonsAvailable());
        speakerLevel=14;const auto before=events.size();route.pollVolumeButtons(20);
        assert(speakerLevel==14 && events.size()==before); // no doubled key step
        physical=AudioTarget_Headphone;route.pollVolumeButtons(40);assert(headphoneLevel==14);
        headphoneLevel=3;route.pollVolumeButtons(60);assert(speakerLevel==3);
        physical=AudioTarget_Speaker;route.pollVolumeButtons(80);
        assert(speakerLevel==3 && headphoneLevel==7); // separate headset memory
        speakerLevel=5;route.pollVolumeButtons(100);assert(headphoneLevel==7);
        physical=AudioTarget_Headphone;route.pollVolumeButtons(120);assert(headphoneLevel==5);
        route.setEnabled(false);assert(headphoneLevel==7 && speakerLevel==5);
        headphoneLevel=4;route.pollVolumeButtons(140);route.poll();
        assert(headphoneLevel==4 && speakerLevel==5); // automatic mode untouched
        route.setEnabled(true);assert(headphoneLevel==5);
        route.setEnabled(false);assert(headphoneLevel==4);
    }
    reset();
    {
        speakerLevel=0;uu::SpeakerOutput route;start(route);
        assert(route.playbackVolume(100)==0 && headphoneLevel==0);
        volumeReadError=20;route.pollVolumeButtons(20);
        assert(route.volumeLevel()==-1 && route.playbackVolume(100)==0 && !route.volumeButtonsAvailable());
        const int reads=volumeReads;route.pollVolumeButtons(40);assert(volumeReads==reads);
        volumeReadError=0;route.poll();assert(route.volumeButtonsAvailable());
        headphoneLevel=1;route.pollVolumeButtons(60);assert(route.playbackVolume(100)==100);
        headphoneLevel=0;route.pollVolumeButtons(80);route.setEnabled(false);
        assert(route.playbackVolume(65)==65 && headphoneLevel==7);
    }
    reset();
    {
        uu::SpeakerOutput route;start(route);headphoneLevel=0;volumeWriteError=21;
        route.pollVolumeButtons(20);
        assert(speakerLevel==15 && !route.volumeButtonsAvailable() && route.volumeError()==21);
        volumeWriteError=0;route.poll();assert(speakerLevel==0 && route.playbackVolume(100)==0);
        headphoneWriteError=22;route.setEnabled(false);
        assert(route.state()==S::Failed && route.forced() && headphoneLevel==0);
        assert(forced==AudioTarget_Speaker); // restore the headset BEFORE releasing the route
        headphoneWriteError=0;route.setEnabled(false);
        assert(!route.forced() && headphoneLevel==7 && route.state()==S::Automatic);
    }
    reset();
    {
        uu::SpeakerOutput route;start(route);physical=AudioTarget_Speaker;
        headphoneWriteError=23;route.pollVolumeButtons(20);
        assert(!route.volumeButtonsAvailable() && route.state()==S::Requested);
        headphoneWriteError=0;route.poll();assert(route.volumeButtonsAvailable() && headphoneLevel==7);
        physical=AudioTarget_Headphone;route.pollVolumeButtons(40);assert(headphoneLevel==15);
    }
    reset();
    {
        headphoneCap=10;uu::SpeakerOutput route;start(route);
        assert(!route.volumeButtonsAvailable() && route.volumeError()!=0 && speakerLevel==15);
        route.setEnabled(false);assert(headphoneLevel==7); // do not change the hearing limiter
    }
    reset();
    {
        muteError=24;uu::SpeakerOutput route;start(route);
        assert(!route.volumeButtonsAvailable() && headphoneLevel==7);
        muteError=0;route.poll();assert(route.volumeButtonsAvailable() && headphoneLevel==15);
        physicalError=25;route.pollVolumeButtons(20);assert(route.volumeError()==25);
        physicalError=0;route.poll();assert(route.volumeButtonsAvailable());
        physical=AudioTarget_UsbOutputDevice;route.pollVolumeButtons(40);
        assert(headphoneLevel==7 && !route.volumeButtonsAvailable());
        physical=AudioTarget_Speaker;route.poll();assert(route.volumeButtonsAvailable());
    }
    reset();
    {
        uu::SpeakerOutput route;route.setStreaming(true);initError=1;route.setEnabled(true);
        assert(route.state()==S::Failed && route.error()==1 && writes.empty());
        initError=0;readError=2;route.setEnabled(true);
        assert(route.state()==S::Failed && route.error()==2 && writes.empty());
        readError=0;setError=3;route.setEnabled(true);
        assert(route.state()==S::Failed && route.error()==3 && overrides.empty());
        setError=0;forceError=4;route.setEnabled(true);
        assert(route.state()==S::Failed && route.error()==4 && target==AudioTarget_Tv);
        forceError=0;route.setEnabled(true);assert(route.forced());
        releaseError=5;route.setForeground(false);
        assert(route.state()==S::Failed && route.error()==5 && route.forced() && headphoneLevel==7);
        releaseError=0;route.setEnabled(false);assert(!route.forced() && target==AudioTarget_Tv);
    }
    reset();
    {
        uu::SpeakerOutput route;start(route);target=AudioTarget_UsbOutputDevice;
        route.poll();assert(route.state()==S::Unconfirmed);
        route.setEnabled(false);assert(target==AudioTarget_UsbOutputDevice && headphoneLevel==7);
    }
    reset();
    {
        uu::SpeakerOutput route;start(route);setError=6;route.setEnabled(false);
        assert(!route.forced() && route.state()==S::Failed && route.error()==6);
        setError=0;route.setEnabled(false);assert(route.state()==S::Automatic && target==AudioTarget_Tv);
    }
    reset();
    {
        physical=AudioTarget_Speaker;uu::SpeakerOutput route;start(route);
        // The jack or input service may change the applied hardware route
        // while the saved default still reads Speaker.
        forced=AudioTarget_Headphone;physical=AudioTarget_Headphone;
        route.pollVolumeButtons(20);
        assert(forced==AudioTarget_Speaker && overrides.size()==2);
        route.pollVolumeButtons(40);route.poll();
        assert(overrides.size()==2);
        forced=AudioTarget_Headphone;route.refreshRoute();
        assert(forced==AudioTarget_Speaker && overrides.size()==3);
        assert(writes.size()==1 && headphoneLevel==speakerLevel);
        forceError=33;route.refreshRoute();route.poll();
        assert(route.state()==S::Unconfirmed && route.error()==33);
        forceError=0;forced=AudioTarget_Headphone;route.setEnabled(true);route.poll();
        assert(forced==AudioTarget_Speaker && route.state()==S::Requested && route.error()==0);
        assert(std::count(overrides.begin(),overrides.end(),AudioTarget_Invalid)==0);
        target=AudioTarget_UsbOutputDevice;route.setEnabled(true);
        assert(target==AudioTarget_Speaker);
        route.setEnabled(false);const auto count=overrides.size();
        route.refreshRoute();route.pollVolumeButtons(60);
        assert(target==AudioTarget_UsbOutputDevice && forced==AudioTarget_Invalid);
        assert(overrides.size()==count && headphoneLevel==7);
    }
    reset();
    {
        uu::SpeakerOutput route;start(route);
        route.pollVolumeButtons(100);
        forced=AudioTarget_Headphone;
        route.pollVolumeButtons(349);
        assert(forced==AudioTarget_Headphone);
        route.pollVolumeButtons(350);
        assert(forced==AudioTarget_Speaker);
        // A later input-driver update can arrive after the first retry while
        // the saved default and physical jack queries remain unchanged.
        forced=AudioTarget_Headphone;speakerMuted=true;
        route.pollVolumeButtons(849);
        assert(forced==AudioTarget_Headphone && speakerMuted);
        route.pollVolumeButtons(850);
        assert(forced==AudioTarget_Speaker && !speakerMuted);
        const auto count=overrides.size();
        route.pollVolumeButtons(6000);route.poll();
        assert(overrides.size()==count); // no steady-state output forcing
        route.refreshRoute();route.pollVolumeButtons(6100);
        route.setEnabled(false);
        const auto disabledCount=overrides.size();
        route.pollVolumeButtons(9000);
        assert(overrides.size()==disabledCount && forced==AudioTarget_Invalid);
    }
    std::cout<<"speaker routing, native volume sync, hotplug memory, mute and cleanup passed\n";
}
