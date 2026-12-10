#ifdef NDEBUG
#undef NDEBUG
#endif
#include "stream_health.hpp"
#include <cassert>
#include <iostream>
#include <limits>
using namespace uu;
struct Stream {
    StreamHealthMonitor monitor;
    StreamHealthSample sample;
    int64_t now=10000;
    Stream(){sample.epoch=1;sample.ssrc=123;sample.strict=true;sample.rtt=40;sample.gapPct=0;sample.jitterMs=2;}
    StreamHealthStatus step(unsigned fps=60) {
        now+=1000;sample.at=now;sample.packets+=fps*8;sample.accepted+=fps;
        sample.decoded+=fps;sample.published+=fps;sample.presented+=fps;
        return monitor.observe(sample,now);
    }
    void warm(unsigned fps=60){for(int i=0;i<5;++i)step(fps);}
};
int main(){
    assert(latencyHealth(-1)==HealthLevel::Unknown);
    assert(latencyHealth(79)==HealthLevel::Normal);
    assert(latencyHealth(80)==HealthLevel::Warning);
    assert(latencyHealth(150)==HealthLevel::Poor);
    assert(initialGapHealth(-1)==HealthLevel::Unknown);
    assert(initialGapHealth(std::numeric_limits<double>::quiet_NaN())==HealthLevel::Unknown);
    {
        Stream s;s.warm();const auto h=s.step();
        assert(h.receive==HealthLevel::Normal && h.playback==HealthLevel::Normal);
    }
    { // A static/30-FPS source is not bad just because the preference says 60.
        Stream s;s.warm(30);const auto h=s.step(30);
        assert(h.receive==HealthLevel::Normal && h.playback==HealthLevel::Normal);
    }
    { // Captured field condition: low RTT can coexist with long receiving waits.
        Stream s;s.warm();++s.sample.wait100;
        const auto h=s.step();assert(h.latency==HealthLevel::Normal);
        assert(h.receive==HealthLevel::Poor && h.receiveReason==HealthReason::ReceiveWait);
        auto duplicate=s.monitor.observe(s.sample,s.now+1);
        assert(duplicate.waitOver100==1); // no second counter observation
        s.step();s.step();assert(s.step().receive==HealthLevel::Normal);
    }
    {
        Stream s;s.warm();++s.sample.waitingIdr;
        assert(s.step().receiveReason==HealthReason::KeyframeRecovery);
    }
    { // Receiving repair does not become a claim of permanent packet loss.
        Stream s;s.warm();++s.sample.nacks;++s.sample.rtx;
        const auto h=s.step();assert(h.receive==HealthLevel::Warning);
        assert(h.receiveReason==HealthReason::PacketRepair && h.playback==HealthLevel::Normal);
    }
    {
        Stream s;s.warm();s.sample.rtt=180;
        const auto h=s.step();assert(h.latency==HealthLevel::Poor && h.receiveReason==HealthReason::HighLatency);
    }
    {
        Stream s;s.warm();++s.sample.decodeErrors;
        const auto h=s.step();assert(h.playback==HealthLevel::Poor);
        assert(h.playbackReason==HealthReason::DecodeError && h.receive==HealthLevel::Normal);
    }
    {
        Stream s;s.warm();s.sample.published+=40;
        assert(s.step().playbackReason==HealthReason::PlaybackCatchup);
    }
    { // Sampling phase changes must not label steady rendering as slow.
        Stream s;s.warm();s.now+=2000;s.sample.at+=1000;
        s.sample.packets+=480;s.sample.accepted+=60;s.sample.decoded+=60;
        s.sample.published+=60;s.sample.presented+=120;
        assert(s.monitor.observe(s.sample,s.now).playback==HealthLevel::Normal);
        s.now+=1000;s.sample.at+=2000;s.sample.packets+=960;s.sample.accepted+=120;
        s.sample.decoded+=120;s.sample.published+=120;s.sample.presented+=60;
        assert(s.monitor.observe(s.sample,s.now).playback==HealthLevel::Normal);
    }
    { // Old session data and counter resets must not produce a huge loss rate.
        Stream s;s.warm();++s.sample.epoch;s.sample.packets=0;s.sample.decoded=0;s.sample.accepted=0;
        assert(s.step().receive==HealthLevel::Unknown);
        auto h=s.monitor.observe(s.sample,s.now+4000);
        assert(h.latency==HealthLevel::Unknown && h.receiveReason==HealthReason::Stale);
        h=s.monitor.observe(s.sample,s.now+4001,false);
        assert(h.receive==HealthLevel::Unknown && h.receiveReason==HealthReason::Sampling);
    }
    std::cout<<"stream health: field waits, repair, playback, stale data and reset cases passed\n";
}
