#include "speaker_output.hpp"
#include "diagnostics.hpp"
#include <string>
#include <algorithm>
#include <cstdio>
#ifdef __SWITCH__
#include <switch.h>
#endif

namespace uu {
SpeakerOutput::~SpeakerOutput(){
    std::lock_guard lock(mutex_);
    restoreLocked();
#ifdef __SWITCH__
    if(initialized_)audctlExit();
#endif
}
void SpeakerOutput::setEnabled(bool enabled){
    std::lock_guard lock(mutex_);
#ifdef __SWITCH__
    if(enabled && enabled_ && forced_ && streaming_ && foreground_){
        AudioTarget current=AudioTarget_Invalid;
        if(R_SUCCEEDED(audctlGetDefaultTarget(&current)) && current==AudioTarget_Speaker){
            refreshRouteLocked("menu");
            syncVolumeLocked(true);
            return;
        }
    }
#endif
    if(enabled && (owned_ || forced_) && !restoreLocked())return;
    enabled_=enabled;attempted_=false;updateLocked();
}
void SpeakerOutput::setStreaming(bool streaming){
    std::lock_guard lock(mutex_);
    if(streaming_==streaming)return;
    streaming_=streaming;attempted_=false;updateLocked();
}
void SpeakerOutput::setForeground(bool foreground){
    std::lock_guard lock(mutex_);
    if(foreground_==foreground)return;
    foreground_=foreground;attempted_=false;updateLocked();
}
void SpeakerOutput::refreshRoute(){
    std::lock_guard lock(mutex_);
    refreshRouteLocked("input");
}
void SpeakerOutput::refreshRouteLocked(const char *reason){
    requestSpeakerLocked(reason);
    if(enabled_ && forced_ && streaming_ && foreground_){
        routeRefreshRemaining_=2;
        routeRefreshArmed_=false;
    }
}
void SpeakerOutput::requestSpeakerLocked(const char *reason){
#ifdef __SWITCH__
    if(!enabled_ || !forced_ || !streaming_ || !foreground_)return;
    Result rc=audctlSetOutputTarget(AudioTarget_Speaker);
    if(R_SUCCEEDED(rc))rc=audctlSetTargetMute(AudioTarget_Speaker,false);
    diagnostic((std::string("speaker-output-refresh-")+reason+(R_SUCCEEDED(rc)?"-requested":"-rc-"+std::to_string(rc))).c_str());
    routeRefreshError_=rc;
    if(R_FAILED(rc))state_=State::Unconfirmed;
    auditRouteLocked();
#else
    (void)reason;
#endif
}
void SpeakerOutput::settleRouteLocked(uint32_t nowMs){
    if(!enabled_ || !forced_ || !streaming_ || !foreground_ || !routeRefreshRemaining_)return;
    if(!routeRefreshArmed_){
        routeRefreshAt_=nowMs+250;
        routeRefreshArmed_=true;
        return;
    }
    if(int32_t(nowMs-routeRefreshAt_)<0)return;
    requestSpeakerLocked("settle");
    --routeRefreshRemaining_;
    routeRefreshAt_=nowMs+500;
}
void SpeakerOutput::auditRouteLocked(){
#ifdef __SWITCH__
    if(!initialized_)return;
    AudioTarget target=AudioTarget_Invalid,detected=AudioTarget_Invalid;
    s32 speaker=-1,headphone=-1;
    bool speakerMuted=false,headphoneMuted=false;
    const Result rt=audctlGetDefaultTarget(&target);
    const Result rd=audctlGetActiveOutputTarget(&detected);
    const Result rs=audctlGetTargetVolume(&speaker,AudioTarget_Speaker);
    const Result rh=audctlGetTargetVolume(&headphone,AudioTarget_Headphone);
    const Result ms=audctlIsTargetMute(&speakerMuted,AudioTarget_Speaker);
    const Result mh=audctlIsTargetMute(&headphoneMuted,AudioTarget_Headphone);
    char line[240];
    std::snprintf(line,sizeof line,
        "speaker-audit-default-%u-rc-%u-detected-%u-rc-%u-spk-%d-rc-%u-mute-%d-rc-%u-hp-%d-rc-%u-mute-%d-rc-%u",
        unsigned(target),unsigned(rt),unsigned(detected),unsigned(rd),
        int(speaker),unsigned(rs),int(speakerMuted),unsigned(ms),
        int(headphone),unsigned(rh),int(headphoneMuted),unsigned(mh));
    diagnostic(line);
#endif
}
bool SpeakerOutput::restoreLocked(){
    // Restore the real headphone profile BEFORE automatic output can select it.
    if(!restoreHeadphoneLocked()){lastError_=volumeError_;state_=State::Failed;return false;}
    volumeSyncReady_=false;volumeSyncFailed_=false;
    jackKnown_=false;routeRefreshError_=0;
    routeRefreshRemaining_=0;routeRefreshArmed_=false;
#ifdef __SWITCH__
    if(forced_){
        // Target zero releases the manual override. The active-target query
        // reports jack presence; restoring that value would force headphones.
        const Result rc=audctlSetOutputTarget(AudioTarget_Invalid);
        if(R_FAILED(rc)){
            lastError_=rc;state_=State::Failed;
            diagnostic(("speaker-output-release-rc-"+std::to_string(rc)).c_str());
            return false;
        }
        forced_=false;diagnostic("speaker-output-automatic-restored");
    }
    if(owned_){
        AudioTarget current=AudioTarget_Invalid;
        const Result query=audctlGetDefaultTarget(&current);
        if(R_FAILED(query)){
            lastError_=query;state_=State::Failed;
            diagnostic(("speaker-output-restore-read-rc-"+std::to_string(query)).c_str());
            return false;
        }
        // Preserve a route subsequently chosen by the user/system.
        if(current!=AudioTarget_Speaker){
            owned_=false;diagnostic("speaker-output-restore-skipped-route-changed");
        }else{
            const Result rc=audctlSetDefaultTarget(AudioTarget(savedTarget_),0,0);
            if(R_FAILED(rc)){
                lastError_=rc;state_=State::Failed;
                diagnostic(("speaker-output-restore-rc-"+std::to_string(rc)).c_str());
                return false; // Retain ownership for a later cleanup attempt.
            }
            owned_=false;diagnostic("speaker-output-restored");
        }
    }
#endif
    return true;
}
void SpeakerOutput::updateLocked(){
    if(!enabled_ || !streaming_ || !foreground_){
        if(restoreLocked()){
            lastError_=0;volumeError_=0;
            state_=enabled_?State::Waiting:State::Automatic;
        }
        return;
    }
    if(owned_ || forced_ || attempted_)return;
    attempted_=true;
#ifdef __SWITCH__
    auto fail=[this](Result rc,const char *step){
        lastError_=rc;state_=State::Failed;
        diagnostic((std::string("speaker-output-")+step+"-rc-"+std::to_string(rc)).c_str());
    };
    if(!initialized_){
        const Result rc=audctlInitialize();
        if(R_FAILED(rc)){fail(rc,"initialize");return;}
        initialized_=true;
    }
    AudioTarget target=AudioTarget_Invalid;
    const Result query=audctlGetDefaultTarget(&target);
    if(R_FAILED(query)){fail(query,"read");return;}
    savedTarget_=uint32_t(target);
    const Result rc=audctlSetDefaultTarget(AudioTarget_Speaker,0,0);
    if(R_FAILED(rc)){owned_=false;fail(rc,"set");return;}
    owned_=true;
    const Result force=audctlSetOutputTarget(AudioTarget_Speaker);
    if(R_FAILED(force)){
        if(restoreLocked())fail(force,"force");
        return;
    }
    forced_=true;
    lastError_=0;state_=State::Requested;
    diagnostic("speaker-output-forced-requested");
    volumeRangeReady_=false;
    // Clear legacy mic6/7 native mute once. Zero uses playback gain only.
    unmutePending_=true;
    syncVolumeLocked(true);
    routeRefreshRemaining_=2;
    routeRefreshArmed_=false;
    auditRouteLocked();
#else
    state_=State::Failed;lastError_=1;
#endif
}
void SpeakerOutput::poll(){
    std::lock_guard lock(mutex_);
    if(!enabled_ || !streaming_ || !foreground_ || !attempted_ || state_==State::Failed)return;
#ifdef __SWITCH__
    // GetActiveOutputTarget still reports a plugged jack while a manual
    // speaker override is active. It cannot confirm the effective route.
    AudioTarget current=AudioTarget_Invalid;
    const Result rc=audctlGetDefaultTarget(&current);
    const auto next=R_SUCCEEDED(rc) && current==AudioTarget_Speaker && !routeRefreshError_?State::Requested:State::Unconfirmed;
    if(next!=state_){
        if(next==State::Requested)diagnostic("speaker-output-forced-request-retained");
        else diagnostic(("speaker-output-default-target-"+std::to_string(uint32_t(current))).c_str());
    }
    lastError_=rc;state_=next;
    if(forced_)syncVolumeLocked(true);
#endif
}
bool SpeakerOutput::refreshVolumeLocked(){
#ifdef __SWITCH__
    auto failed=[this](Result rc){
        if(volumeError_!=rc)diagnostic(("speaker-volume-read-rc-"+std::to_string(rc)).c_str());
        volumeError_=rc;volumeLevel_=-1;return false;
    };
    if(!volumeRangeReady_){
        s32 minimum=0,maximum=0;
        Result rc=audctlGetTargetVolumeMin(&minimum);
        if(R_FAILED(rc))return failed(rc);
        rc=audctlGetTargetVolumeMax(&maximum);
        if(R_FAILED(rc))return failed(rc);
        if(minimum<0 || maximum<=minimum || maximum>15)return failed(0xFFFF0001U);
        volumeMinimum_=minimum;volumeMaximum_=maximum;volumeRangeReady_=true;
    }
    s32 value=0;
    const Result rc=audctlGetTargetVolume(&value,AudioTarget_Speaker);
    if(R_FAILED(rc))return failed(rc);
    if(value<volumeMinimum_ || value>volumeMaximum_)return failed(0xFFFF0001U);
    volumeLevel_=value;zeroLevelMute_=value==volumeMinimum_;
    volumeError_=0;return true;
#else
    return false;
#endif
}
bool SpeakerOutput::restoreHeadphoneLocked(){
#ifdef __SWITCH__
    if(headphoneShadowOwned_){
        Result rc=audctlSetTargetVolume(AudioTarget_Headphone,savedHeadphoneLevel_);
        if(R_SUCCEEDED(rc))rc=audctlSetTargetMute(AudioTarget_Headphone,savedHeadphoneMute_);
        if(R_FAILED(rc)){
            volumeError_=rc;
            diagnostic(("speaker-headphone-restore-rc-"+std::to_string(rc)).c_str());
            return false; // Keep the saved profile and ownership for a retry.
        }
        headphoneShadowOwned_=false;
        diagnostic("speaker-headphone-profile-restored");
    }
#endif
    lastHeadphoneLevel_=-1;lastSpeakerLevel_=-1;
    return true;
}
void SpeakerOutput::syncVolumeLocked(bool retry){
#ifdef __SWITCH__
    if(!forced_ || !enabled_ || !streaming_ || !foreground_ || (volumeSyncFailed_ && !retry))return;
    auto fail=[this](Result rc,const char *step){
        if(!volumeSyncFailed_ || volumeError_!=rc)
            diagnostic((std::string("speaker-volume-")+step+"-rc-"+std::to_string(rc)).c_str());
        volumeError_=rc;volumeSyncReady_=false;volumeSyncFailed_=true;
    };
    if(unmutePending_){
        const Result rc=audctlSetTargetMute(AudioTarget_Speaker,false);
        if(R_FAILED(rc)){fail(rc,"unmute");return;}
        unmutePending_=false;
    }
    if(!refreshVolumeLocked()){volumeSyncReady_=false;volumeSyncFailed_=true;return;}
    AudioTarget physical=AudioTarget_Invalid;
    Result rc=audctlGetActiveOutputTarget(&physical);
    if(R_FAILED(rc)){fail(rc,"detector");return;}
    const bool plugged=physical==AudioTarget_Headphone;
    if(jackKnown_ && jackPresent_!=plugged)
        refreshRouteLocked(plugged?"jack-in":"jack-out");
    jackKnown_=true;
    jackPresent_=plugged;
    if(physical!=AudioTarget_Headphone){
        if(!restoreHeadphoneLocked()){volumeSyncReady_=false;volumeSyncFailed_=true;return;}
        // Without a jack, native volume keys already control Speaker.
        volumeSyncReady_=physical==AudioTarget_Speaker;
        volumeSyncFailed_=!volumeSyncReady_;
        volumeError_=volumeSyncReady_?0:0xFFFF0002U;
        return;
    }
    s32 headphone=0;
    rc=audctlGetTargetVolume(&headphone,AudioTarget_Headphone);
    if(R_FAILED(rc)){fail(rc,"headphone-read");return;}
    if(headphone<volumeMinimum_ || headphone>volumeMaximum_){fail(0xFFFF0001U,"headphone-range");return;}
    if(!headphoneShadowOwned_){
        bool muted=false;
        rc=audctlIsTargetMute(&muted,AudioTarget_Headphone);
        if(R_FAILED(rc)){fail(rc,"headphone-mute-read");return;}
        savedHeadphoneLevel_=headphone;savedHeadphoneMute_=muted;
        headphoneShadowOwned_=true;lastHeadphoneLevel_=-1;
    }
    const int before=volumeLevel_;
    if(lastHeadphoneLevel_>=0 && headphone!=lastHeadphoneLevel_){
        // Native tap/hold repeat and the OS bar own the count. Mirror an
        // absolute level instead of maintaining a second GPIO counter.
        rc=audctlSetTargetVolume(AudioTarget_Speaker,headphone);
        if(R_FAILED(rc)){fail(rc,"speaker-set");return;}
        if(!refreshVolumeLocked()){volumeSyncReady_=false;volumeSyncFailed_=true;return;}
        if(volumeLevel_!=headphone){fail(0xFFFF0003U,"speaker-readback");return;}
    }else if(lastHeadphoneLevel_<0 || volumeLevel_!=lastSpeakerLevel_){
        // At hotplug, align the temporary button target to the speaker before
        // accepting changes. Restore the real headset profile on unplug/exit.
        rc=audctlSetTargetVolume(AudioTarget_Headphone,volumeLevel_);
        if(R_FAILED(rc)){fail(rc,"shadow-set");return;}
        rc=audctlGetTargetVolume(&headphone,AudioTarget_Headphone);
        if(R_FAILED(rc)){fail(rc,"shadow-read");return;}
        if(headphone!=volumeLevel_){fail(0xFFFF0003U,"shadow-readback");return;}
    }
    if(before!=volumeLevel_)diagnostic(("speaker-volume-level-"+std::to_string(volumeLevel_)).c_str());
    if(lastHeadphoneLevel_<0)diagnostic("speaker-volume-native-sync-ready");
    lastHeadphoneLevel_=headphone;lastSpeakerLevel_=volumeLevel_;
    volumeSyncReady_=true;volumeSyncFailed_=false;volumeError_=0;
#else
    (void)retry;
#endif
}
void SpeakerOutput::pollVolumeButtons(uint32_t nowMs){
    std::lock_guard lock(mutex_);
    syncVolumeLocked(false);
    settleRouteLocked(nowMs);
}
SpeakerOutput::State SpeakerOutput::state()const{std::lock_guard lock(mutex_);return state_;}
uint32_t SpeakerOutput::error()const{std::lock_guard lock(mutex_);return routeRefreshError_?routeRefreshError_:lastError_;}
int SpeakerOutput::volumeLevel()const{std::lock_guard lock(mutex_);return volumeLevel_;}
int SpeakerOutput::volumeMaximum()const{std::lock_guard lock(mutex_);return volumeMaximum_;}
uint32_t SpeakerOutput::volumeError()const{std::lock_guard lock(mutex_);return volumeError_;}
bool SpeakerOutput::forced()const{std::lock_guard lock(mutex_);return forced_;}
int SpeakerOutput::playbackVolume(int requestedPercent)const{
    std::lock_guard lock(mutex_);
    // Some forced routes still leak audio at native level zero. Silence only
    // this stream's decoded playback; keep capture and saved stream gain intact.
    // A failed read must not clear a previously confirmed zero-level mute.
    return forced_ && zeroLevelMute_?0:std::clamp(requestedPercent,0,100);
}
bool SpeakerOutput::volumeButtonsAvailable()const{
    std::lock_guard lock(mutex_);
    return forced_ && volumeSyncReady_;
}
}
