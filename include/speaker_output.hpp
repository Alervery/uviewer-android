#pragma once

#include <cstdint>
#include <mutex>

namespace uu {
// Owns a temporary system output override. Capture uses audin separately.
class SpeakerOutput {
public:
    enum class State { Automatic, Waiting, Requested, Active, Unconfirmed, Failed };
    ~SpeakerOutput();
    void setEnabled(bool enabled);
    void setStreaming(bool streaming);
    void setForeground(bool foreground);
    void refreshRoute();
    void poll();
    void pollVolumeButtons(uint32_t nowMs);
    State state() const;
    uint32_t error() const;
    int volumeLevel() const;
    int volumeMaximum() const;
    bool volumeButtonsAvailable() const;
    bool forced() const;
    uint32_t volumeError() const;
    int playbackVolume(int requestedPercent) const;
private:
    mutable std::mutex mutex_;
    bool enabled_=false,streaming_=false,foreground_=true,initialized_=false;
    bool attempted_=false,owned_=false,forced_=false;
    uint32_t savedTarget_=0,lastError_=0;
    int volumeLevel_=-1,volumeMinimum_=0,volumeMaximum_=15;
    uint32_t volumeError_=0;
    bool volumeRangeReady_=false,volumeSyncReady_=false,volumeSyncFailed_=false;
    bool zeroLevelMute_=false,unmutePending_=false;
    bool headphoneShadowOwned_=false,savedHeadphoneMute_=false;
    bool jackKnown_=false,jackPresent_=false;
    uint32_t routeRefreshError_=0;
    unsigned routeRefreshRemaining_=0;
    bool routeRefreshArmed_=false;
    uint32_t routeRefreshAt_=0;
    int savedHeadphoneLevel_=0,lastHeadphoneLevel_=-1,lastSpeakerLevel_=-1;
    State state_=State::Automatic;
    void updateLocked();
    bool restoreLocked();
    bool refreshVolumeLocked();
    void syncVolumeLocked(bool retry);
    bool restoreHeadphoneLocked();
    void refreshRouteLocked(const char *reason);
    void requestSpeakerLocked(const char *reason);
    void settleRouteLocked(uint32_t nowMs);
    void auditRouteLocked();
};
}
