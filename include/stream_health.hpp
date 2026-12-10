#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace uu {
enum class HealthLevel { Unknown, Normal, Warning, Poor };
enum class HealthReason {
    Sampling, None, Stale, HighLatency, InitialGaps, Jitter, PacketRepair,
    ReceiveWait, KeyframeRecovery, ReceiverDiscard, DecodeError, DecodeDiscard, PlaybackCatchup
};
struct StreamHealthStatus {
    HealthLevel latency=HealthLevel::Unknown, receive=HealthLevel::Unknown, playback=HealthLevel::Unknown;
    HealthReason receiveReason=HealthReason::Sampling, playbackReason=HealthReason::Sampling;
    uint64_t waitOver100=0, receiverDiscard=0, decodeDiscard=0, presentationSkip=0;
};
struct StreamHealthSample {
    int64_t at=0;
    uint64_t epoch=0; uint32_t ssrc=0;
    int rtt=-1, blockedMs=0;
    double gapPct=-1, jitterMs=-1;
    bool strict=false;
    uint64_t packets=0, accepted=0, discarded=0, waitingIdr=0, nacks=0, rtx=0;
    uint64_t wait50=0, wait100=0, wait250=0;
    uint64_t decoded=0, published=0, decodeErrors=0, decodeDrops=0, skipped=0, presented=0;
};
inline HealthLevel latencyHealth(int rtt) {
    if(rtt<0)return HealthLevel::Unknown;
    return rtt>=150?HealthLevel::Poor:rtt>=80?HealthLevel::Warning:HealthLevel::Normal;
}
inline HealthLevel initialGapHealth(double percent) {
    if(!std::isfinite(percent) || percent<0)return HealthLevel::Unknown;
    return percent>=10?HealthLevel::Poor:percent>=5?HealthLevel::Warning:HealthLevel::Normal;
}
inline const char *healthReasonText(HealthReason reason) {
    switch(reason) {
    case HealthReason::None:return "未见明显异常";
    case HealthReason::Stale:return "统计等待更新";
    case HealthReason::HighLatency:return "近期延迟偏高";
    case HealthReason::InitialGaps:return "初传缺口较多";
    case HealthReason::Jitter:return "抖动偏高";
    case HealthReason::PacketRepair:return "近期有补包";
    case HealthReason::ReceiveWait:return "等待偏长";
    case HealthReason::KeyframeRecovery:return "关键帧恢复";
    case HealthReason::ReceiverDiscard:return "接收恢复或追帧";
    case HealthReason::DecodeError:return "解码出现错误";
    case HealthReason::DecodeDiscard:return "处理端有丢弃";
    case HealthReason::PlaybackCatchup:return "主动追帧";
    default:return "正在采样";
    }
}
// Observe cached statistics only: no sockets, timers, I/O or stream adaptation.
// Receiving/decoding discards describe a pipeline stage, not proof of bad WiFi
// or an overloaded GPU. Target FPS alone never diagnoses a static desktop.
class StreamHealthMonitor {
    struct Signal {HealthLevel level=HealthLevel::Unknown;HealthReason reason=HealthReason::Sampling;int64_t until=0;};
    StreamHealthSample previous_{};
    StreamHealthStatus status_{};
    Signal receive_,playback_;
    int64_t warmUntil_=0;
    int64_t observedAt_=0;
    bool havePrevious_=false;
    static uint64_t delta(uint64_t a,uint64_t b){return a>=b?a-b:0;}
    static void latch(Signal &held,HealthLevel level,HealthReason reason,int64_t now) {
        if(now>=held.until || int(level)>=int(held.level)) {
            held.level=level;held.reason=reason;
            held.until=int(level)>=int(HealthLevel::Warning)?now+2500:now;
        }
    }
  public:
    void reset(){*this=StreamHealthMonitor{};}
    StreamHealthStatus observe(const StreamHealthSample &s,int64_t now,bool streaming=true) {
        if(!streaming){reset();return status_;}
        if(s.at<=0 || now<s.at || now-s.at>3500) {
            reset();status_.receiveReason=status_.playbackReason=HealthReason::Stale;return status_;
        }
        status_.latency=latencyHealth(s.rtt);
        if(!havePrevious_ || previous_.epoch!=s.epoch || previous_.ssrc!=s.ssrc ||
           s.at<previous_.at || s.at-previous_.at>5000 || s.packets<previous_.packets ||
           s.accepted<previous_.accepted || s.decoded<previous_.decoded || s.presented<previous_.presented) {
            const auto latency=status_.latency;reset();status_.latency=latency;
            previous_=s;observedAt_=now;havePrevious_=true;warmUntil_=now+3000;return status_;
        }
        if(s.at==previous_.at)return status_; // UI copies must not count as new samples.
        const auto old=previous_;
        const auto observedElapsed=now-observedAt_,sourceElapsed=s.at-old.at;
        previous_=s;observedAt_=now;
        status_.waitOver100=delta(s.wait100,old.wait100);
        status_.receiverDiscard=delta(s.discarded,old.discarded);
        status_.decodeDiscard=delta(s.decodeDrops,old.decodeDrops);
        status_.presentationSkip=delta(s.skipped,old.skipped);
        if(now<warmUntil_)return status_;
        const auto packets=delta(s.packets,old.packets),accepted=delta(s.accepted,old.accepted);
        const auto decoded=delta(s.decoded,old.decoded),published=delta(s.published,old.published);
        const auto shown=delta(s.presented,old.presented);
        HealthLevel net=packets?HealthLevel::Normal:HealthLevel::Unknown;
        HealthReason netReason=packets?HealthReason::None:HealthReason::Sampling;
        auto raise=[&](HealthLevel level,HealthReason reason){if(int(level)>=int(net)){net=level;netReason=reason;}};
        if(status_.latency==HealthLevel::Warning || status_.latency==HealthLevel::Poor)
            raise(status_.latency,HealthReason::HighLatency);
        if(std::isfinite(s.gapPct) && s.gapPct>=5)raise(HealthLevel::Warning,HealthReason::InitialGaps);
        if(std::isfinite(s.jitterMs) && s.jitterMs>=30)raise(HealthLevel::Warning,HealthReason::Jitter);
        if(delta(s.nacks,old.nacks) || delta(s.rtx,old.rtx))raise(HealthLevel::Warning,HealthReason::PacketRepair);
        if(s.strict) {
            if(status_.receiverDiscard) {
                const double ratio=100.0*status_.receiverDiscard/std::max<uint64_t>(1,accepted+status_.receiverDiscard);
                raise(ratio>=15?HealthLevel::Poor:HealthLevel::Warning,HealthReason::ReceiverDiscard);
            }
            if(delta(s.wait50,old.wait50) || s.blockedMs>50)raise(HealthLevel::Warning,HealthReason::ReceiveWait);
            if(status_.waitOver100 || delta(s.wait250,old.wait250) || s.blockedMs>150)
                raise(HealthLevel::Poor,HealthReason::ReceiveWait);
            if(delta(s.waitingIdr,old.waitingIdr))raise(HealthLevel::Poor,HealthReason::KeyframeRecovery);
        }
        HealthLevel local=(decoded || published || shown)?HealthLevel::Normal:HealthLevel::Unknown;
        HealthReason localReason=int(local)==int(HealthLevel::Normal)?HealthReason::None:HealthReason::Sampling;
        // Source counters are timestamped by the worker; presentation counters
        // by the UI. Compare rates, not unequal-duration raw count windows.
        const double expectedShown=sourceElapsed>0 && observedElapsed>0?
            double(published)*double(observedElapsed)/double(sourceElapsed):double(shown);
        if(status_.presentationSkip || (published>=10 && double(shown)+3<expectedShown)) {
            local=published>=10 && double(shown)+3<expectedShown && double(shown)<expectedShown*.7?
                HealthLevel::Poor:HealthLevel::Warning;
            localReason=HealthReason::PlaybackCatchup;
        }
        if(status_.decodeDiscard) {
            const double ratio=100.0*status_.decodeDiscard/std::max<uint64_t>(1,decoded+status_.decodeDiscard);
            local=ratio>=15?HealthLevel::Poor:HealthLevel::Warning;localReason=HealthReason::DecodeDiscard;
        }
        if(delta(s.decodeErrors,old.decodeErrors)){local=HealthLevel::Poor;localReason=HealthReason::DecodeError;}
        latch(receive_,net,netReason,now);latch(playback_,local,localReason,now);
        status_.receive=receive_.level;status_.receiveReason=receive_.reason;
        status_.playback=playback_.level;status_.playbackReason=playback_.reason;
        return status_;
    }
};
} // namespace uu
