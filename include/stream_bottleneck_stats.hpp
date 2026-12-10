#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <memory>
#include <limits>
#include <mutex>
#include <string>

namespace uu {
// Local observation identity, never a network/session credential. A transport
// passes the same identity to its dispatch queue. Zero means unavailable.
inline uint64_t nextBottleneckGeneration() {
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}
struct ObservationClock {
    uint64_t operator()() const noexcept {
        return uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    }
};
inline uint64_t observedElapsedUs(uint64_t end, uint64_t start) noexcept {
    return end >= start ? end-start : 0;
}
inline uint64_t observedDecodeMaxUs(double milliseconds) noexcept {
    if(!(milliseconds>0))return 0;
    const auto us=milliseconds*1000.0;
    if(!std::isfinite(us) || us>=double(std::numeric_limits<uint64_t>::max()))
        return std::numeric_limits<uint64_t>::max();
    return uint64_t(us);
}
struct DurationObservation {
    uint64_t count=0, totalUs=0, maxUs=0, ge8ms=0, ge16ms=0;
};
class AtomicDurationObservation {
    std::atomic<uint64_t> count_{0}, totalUs_{0}, maxUs_{0}, ge8ms_{0}, ge16ms_{0};
  public:
    void record(uint64_t us) noexcept {
        totalUs_.fetch_add(us,std::memory_order_relaxed);
        auto maximum=maxUs_.load(std::memory_order_relaxed);
        while(maximum<us && !maxUs_.compare_exchange_weak(maximum,us,std::memory_order_relaxed)) {}
        if(us>=8000) ge8ms_.fetch_add(1,std::memory_order_relaxed);
        if(us>=16000) ge16ms_.fetch_add(1,std::memory_order_relaxed);
        count_.fetch_add(1,std::memory_order_relaxed);
    }
    DurationObservation snapshot() const noexcept {
        return {count_.load(std::memory_order_relaxed),totalUs_.load(std::memory_order_relaxed),
            maxUs_.load(std::memory_order_relaxed),ge8ms_.load(std::memory_order_relaxed),
            ge16ms_.load(std::memory_order_relaxed)};
    }
};
enum class MediaSendClass : size_t { Rtcp, RtpEf, RtpAf42, Other, Count };
// Classify plaintext headers before protection. EF/AF42 are Track's DSCP
// labels, not a claim that a payload type always represents audio/video.
inline MediaSendClass classifyObservedSend(const void *bytes, size_t size, unsigned dscp) noexcept {
    const auto *p=static_cast<const unsigned char *>(bytes);
    if(!p || size<2 || (p[0]>>6)!=2) return MediaSendClass::Other;
    if(p[1]>=192 && p[1]<=223 && size>=8) return MediaSendClass::Rtcp;
    if(size<12) return MediaSendClass::Other;
    if(dscp==46) return MediaSendClass::RtpEf;
    if(dscp==36) return MediaSendClass::RtpAf42;
    return MediaSendClass::Other;
}
struct MediaSendObservation {
    uint64_t started=0, completed=0, rejected=0, exceptions=0, outgoingStarted=0;
    DurationObservation wait, outgoing;
};
struct MediaSendSnapshot {
    uint64_t generation=0;
    bool stopped=false;
    std::array<MediaSendObservation,size_t(MediaSendClass::Count)> traffic{};
};
class MediaSendObserver {
    struct Counters {
        std::atomic<uint64_t> started{0},completed{0},rejected{0},exceptions{0},outgoingStarted{0};
        AtomicDurationObservation wait,outgoing;
    };
    const uint64_t generation_=nextBottleneckGeneration();
    std::atomic<bool> stopped_{false};
    std::array<Counters,size_t(MediaSendClass::Count)> traffic_;
    struct Registry { std::mutex mutex; std::weak_ptr<MediaSendObserver> latest; };
    static Registry &registry() { static auto *value=new Registry; return *value; }
  public:
    static std::shared_ptr<MediaSendObserver> create() {
        auto result=std::make_shared<MediaSendObserver>();
        auto &r=registry();std::lock_guard lock(r.mutex);r.latest=result;return result;
    }
    uint64_t generation() const noexcept { return generation_; }
    void stop() noexcept { stopped_.store(true,std::memory_order_relaxed); }
    void started(MediaSendClass kind) noexcept { traffic_[size_t(kind)].started.fetch_add(1,std::memory_order_relaxed); }
    void locked(MediaSendClass kind,uint64_t us) noexcept { traffic_[size_t(kind)].wait.record(us); }
    void outgoingStarted(MediaSendClass kind) noexcept { traffic_[size_t(kind)].outgoingStarted.fetch_add(1,std::memory_order_relaxed); }
    void finished(MediaSendClass kind,bool accepted,bool exception) noexcept {
        auto &c=traffic_[size_t(kind)];
        if(exception)c.exceptions.fetch_add(1,std::memory_order_relaxed);
        else if(!accepted)c.rejected.fetch_add(1,std::memory_order_relaxed);
        c.completed.fetch_add(1,std::memory_order_relaxed);
    }
    void outgoingFinished(MediaSendClass kind,uint64_t us) noexcept { traffic_[size_t(kind)].outgoing.record(us); }
    MediaSendSnapshot snapshot() const noexcept {
        MediaSendSnapshot out;out.generation=generation_;out.stopped=stopped_.load(std::memory_order_relaxed);
        // Independently sampled atomics: cumulative observations, not a
        // transaction. Sampling never acquires the SRTP send mutex.
        for(size_t i=0;i<traffic_.size();++i) {
            const auto &c=traffic_[i];auto &d=out.traffic[i];
            d.started=c.started.load(std::memory_order_relaxed);d.completed=c.completed.load(std::memory_order_relaxed);
            d.rejected=c.rejected.load(std::memory_order_relaxed);d.exceptions=c.exceptions.load(std::memory_order_relaxed);
            d.outgoingStarted=c.outgoingStarted.load(std::memory_order_relaxed);
            d.wait=c.wait.snapshot();d.outgoing=c.outgoing.snapshot();
        }
        return out;
    }
    static bool latestSnapshot(MediaSendSnapshot &out) {
        std::shared_ptr<MediaSendObserver> observer;
        {auto &r=registry();std::lock_guard lock(r.mutex);observer=r.latest.lock();}
        if(!observer)return false;
        out=observer->snapshot();return true;
    }
};
// The scope observes returns and exceptions without catching or changing them.
// It is created before sendMutex, so its destructor runs after that lock is
// released. A blocked attempt remains visible in started-completed.
template<class Clock=ObservationClock> class MediaSendScope {
    MediaSendObserver &observer_;MediaSendClass kind_;Clock clock_;
    uint64_t started_,outgoingAt_=0;
    int exceptions_=std::uncaught_exceptions();
    bool accepted_=false,outgoing_=false;
  public:
    MediaSendScope(MediaSendObserver &observer,MediaSendClass kind,Clock clock={}) noexcept
        :observer_(observer),kind_(kind),clock_(clock),started_(clock_()) { observer_.started(kind_); }
    void locked() noexcept { observer_.locked(kind_,observedElapsedUs(clock_(),started_)); }
    void outgoingStarted() noexcept { outgoing_=true;outgoingAt_=clock_();observer_.outgoingStarted(kind_); }
    void returned(bool accepted) noexcept {
        if(outgoing_)observer_.outgoingFinished(kind_,observedElapsedUs(clock_(),outgoingAt_));
        outgoing_=false;accepted_=accepted;
    }
    ~MediaSendScope() noexcept {
        if(outgoing_)observer_.outgoingFinished(kind_,observedElapsedUs(clock_(),outgoingAt_));
        observer_.finished(kind_,accepted_,std::uncaught_exceptions()>exceptions_);
    }
};
struct DecodeQueueObservation {
    uint64_t auCount=0,auOversize=0,highFrames=0,highBytes=0,gt16ms=0,gt33ms=0;
    int lastWaitMs=0,maxWaitMs=0,oldestWaitMs=0;
    double maxDecodeMs=0;
};
// Only called at the existing two-second perf cadence. The end marker proves
// that the entire record fit. No packet bytes, addresses or credentials enter it.
template<class Dispatch> std::string streamBottleneckLine(uint64_t mediaEpoch,int64_t sampledMs,
    int64_t nowMs,bool dispatchAvailable,const Dispatch &q,bool sendAvailable,
    const MediaSendSnapshot &send,const DecodeQueueObservation &decode) {
    struct Line {
        char bytes[4096]{};size_t size=0;bool ok=true;
        void append(const char *format,unsigned long long a,unsigned long long b=0,
                    unsigned long long c=0,unsigned long long d=0,unsigned long long e=0,
                    unsigned long long f=0) {
            if(!ok)return;
            const int n=std::snprintf(bytes+size,sizeof(bytes)-size,format,a,b,c,d,e,f);
            if(n<0 || size_t(n)>=sizeof(bytes)-size){ok=false;return;}size+=size_t(n);
        }
    } line;
    line.append("stream-bottleneck-v1-av-1-media-epoch-%llu-sampled-ms-%llu-now-ms-%llu",
        mediaEpoch,uint64_t(sampledMs<0?0:sampledMs),uint64_t(nowMs<0?0:nowMs));
    line.append("-md-av-%llu-gen-%llu-time-%llu-stop-%llu-q-%llu-flight-%llu",
        dispatchAvailable,q.generation,q.timingAvailable,q.stopped,q.queued,q.inFlight);
    line.append("-md-hi-pkts-%llu-hi-bytes-%llu-in-%llu-out-%llu-over-%llu-cancel-%llu",
        q.highPackets,q.highBytes,q.accepted,q.delivered,q.overflow,q.cancelled);
    line.append("-md-cbfail-%llu-schedfail-%llu-wait-n-%llu-us-%llu-max-us-%llu-ge8ms-%llu",
        q.callbackFailures,q.schedulingFailures,q.waitSamples,q.waitTotalUs,q.maxWaitUs,q.waitGe8ms);
    line.append("-md-wait-ge16ms-%llu-cb-n-%llu-us-%llu-max-us-%llu-ge8ms-%llu-ge16ms-%llu",
        q.waitGe16ms,q.callbackSamples,q.callbackTotalUs,q.maxCallbackUs,q.callbackGe8ms,q.callbackGe16ms);
    line.append("-send-av-%llu-gen-%llu-stop-%llu-match-%llu-class-track-dscp-1-cumulative-us-1",
        sendAvailable,send.generation,send.stopped,
        dispatchAvailable && sendAvailable && q.generation==send.generation);
    constexpr const char *names[]={"rtcp","rtp_ef","rtp_af42","other"};
    for(size_t i=0;i<send.traffic.size();++i) {
        const auto &c=send.traffic[i];
        char prefix[128];std::snprintf(prefix,sizeof prefix,"-%s-n-%%llu-done-%%llu-reject-%%llu-ex-%%llu-out-start-%%llu",names[i]);
        line.append(prefix,c.started,c.completed,c.rejected,c.exceptions,c.outgoingStarted);
        line.append("-wait-n-%llu-us-%llu-max-us-%llu-ge8ms-%llu-ge16ms-%llu",
            c.wait.count,c.wait.totalUs,c.wait.maxUs,c.wait.ge8ms,c.wait.ge16ms);
        line.append("-out-n-%llu-us-%llu-max-us-%llu-ge8ms-%llu-ge16ms-%llu",
            c.outgoing.count,c.outgoing.totalUs,c.outgoing.maxUs,c.outgoing.ge8ms,c.outgoing.ge16ms);
    }
    line.append("-dq-au-%llu-over-%llu-hi-frames-%llu-hi-bytes-%llu-wait-last-ms-%llu-max-ms-%llu",
        decode.auCount,decode.auOversize,decode.highFrames,decode.highBytes,
        uint64_t(decode.lastWaitMs<0?0:decode.lastWaitMs),uint64_t(decode.maxWaitMs<0?0:decode.maxWaitMs));
    line.append("-dq-oldest-ms-%llu-dec-max-us-%llu-ge16ms-%llu-ge33ms-%llu-end-%llu",
        uint64_t(decode.oldestWaitMs<0?0:decode.oldestWaitMs),
        observedDecodeMaxUs(decode.maxDecodeMs),decode.gt16ms,decode.gt33ms,1);
    return line.ok?std::string(line.bytes,line.size):"stream-bottleneck-v1-av-0-truncated-1-end-0";
}
} // namespace uu
