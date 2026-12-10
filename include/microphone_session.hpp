#pragma once

#include <cstdint>

namespace uu {

// User intent lives for one control session, including automatic reconnection
// to the same computer. Capture is always conditional on foreground and a
// fresh host ACK. A user stop also cancels any scheduled retry.
class MicrophoneSession {
    bool wanted_=false;
    unsigned failures_=0;
    int64_t retryAt_=0,activeSince_=0;
public:
    bool wanted() const { return wanted_; }
    bool ready(int64_t now) const { return wanted_ && now>=retryAt_; }
    void begin(bool enabled) { wanted_=enabled;failures_=0;retryAt_=activeSince_=0; }
    void reconnected() { failures_=0;retryAt_=activeSince_=0; }
    void started(int64_t now) { activeSince_=now; }
    void pause() { activeSince_=0; }
    bool tryAgain(int64_t now) {
        if(!wanted_)return false;
        if(activeSince_ && now-activeSince_>=20000)failures_=0;
        activeSince_=0;
        constexpr int delays[]={250,800,2200,5000};
        retryAt_=now+delays[failures_];
        if(failures_<3)++failures_;
        return true;
    }
};

} // namespace uu
