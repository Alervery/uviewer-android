#include "media_dispatch_queue.hpp"
#include "stream_bottleneck_stats.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <deque>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

extern "C" void uu_cpu_mark(unsigned) noexcept {}
namespace {
void check(bool value) { if(!value)throw std::runtime_error("stream bottleneck regression"); }
struct FakeClock { uint64_t *now; uint64_t operator()()const noexcept{return *now;} };
rtc::message_ptr packet(unsigned id) {
    auto p=std::make_shared<rtc::Message>(12);p->stream=id;return p;
}
void sendObservations() {
    unsigned char rtp[12]={0x80,111},rtcp[8]={0x80,201};
    check(uu::classifyObservedSend(rtcp,sizeof rtcp,46)==uu::MediaSendClass::Rtcp);
    check(uu::classifyObservedSend(rtp,sizeof rtp,46)==uu::MediaSendClass::RtpEf);
    check(uu::classifyObservedSend(rtp,sizeof rtp,36)==uu::MediaSendClass::RtpAf42);
    check(uu::classifyObservedSend(rtp,sizeof rtp,0)==uu::MediaSendClass::Other);
    rtp[1]=80;
    check(uu::classifyObservedSend(rtp,sizeof rtp,46)==uu::MediaSendClass::RtpEf);
    rtp[1]=0x80|96;
    check(uu::classifyObservedSend(rtp,sizeof rtp,36)==uu::MediaSendClass::RtpAf42);
    rtp[1]=111;
    check(uu::classifyObservedSend(rtp,3,46)==uu::MediaSendClass::Other);
    check(uu::classifyObservedSend(nullptr,12,46)==uu::MediaSendClass::Other);
    rtp[0]=0;check(uu::classifyObservedSend(rtp,sizeof rtp,46)==uu::MediaSendClass::Other);
    auto observer=uu::MediaSendObserver::create();
    uint64_t now=1000;
    {
        uu::MediaSendScope<FakeClock> scope(*observer,uu::MediaSendClass::Rtcp,FakeClock{&now});
        check(observer->snapshot().traffic[0].started==1);
        check(observer->snapshot().traffic[0].completed==0); // A blocked attempt is visible.
        now+=8000;scope.locked();scope.outgoingStarted();now+=16000;scope.returned(true);
        now+=100000; // Time after outgoing returns must not inflate outgoing time.
    }
    auto sent=observer->snapshot().traffic[0];
    check(sent.started==1 && sent.completed==1 && sent.rejected==0 && sent.exceptions==0);
    check(sent.wait.count==1 && sent.wait.totalUs==8000 && sent.wait.ge8ms==1 && sent.wait.ge16ms==0);
    check(sent.outgoingStarted==1 && sent.outgoing.count==1 && sent.outgoing.totalUs==16000 && sent.outgoing.ge16ms==1);
    try {
        uu::MediaSendScope<FakeClock> scope(*observer,uu::MediaSendClass::RtpEf,FakeClock{&now});
        now+=15999;scope.locked();scope.outgoingStarted();now+=33000;
        throw std::runtime_error("preserved send failure");
    }catch(const std::runtime_error &e){check(std::string(e.what())=="preserved send failure");}
    const auto failed=observer->snapshot().traffic[1];
    check(failed.completed==1 && failed.exceptions==1 && failed.rejected==0);
    check(failed.wait.maxUs==15999 && failed.wait.ge16ms==0 && failed.outgoing.maxUs==33000);
    {
        uu::MediaSendScope<FakeClock> scope(*observer,uu::MediaSendClass::Other,FakeClock{&now});
        scope.locked(); // Early false return before lower outgoing.
    }
    check(observer->snapshot().traffic[3].rejected==1 && observer->snapshot().traffic[3].outgoing.count==0);
    std::vector<std::thread> counters;
    for(unsigned i=0;i<4;++i)counters.emplace_back([observer] {
        for(unsigned n=0;n<1000;++n) {
            observer->started(uu::MediaSendClass::RtpAf42);
            observer->locked(uu::MediaSendClass::RtpAf42,16000);
            observer->finished(uu::MediaSendClass::RtpAf42,true,false);
        }
    });
    for(auto &thread:counters)thread.join();
    const auto concurrent=observer->snapshot().traffic[2];
    check(concurrent.started==4000 && concurrent.completed==4000 && concurrent.wait.count==4000);
    check(concurrent.wait.totalUs==64000000 && concurrent.wait.ge16ms==4000);
    observer->stop();check(observer->snapshot().stopped);
    auto replacement=uu::MediaSendObserver::create();uu::MediaSendSnapshot latest;
    check(replacement->generation()!=observer->generation());
    check(uu::MediaSendObserver::latestSnapshot(latest) && latest.generation==replacement->generation());
    check(latest.traffic[0].started==0 && !latest.stopped);
    { uu::MediaSendScope scope(*replacement,uu::MediaSendClass::Other);scope.locked();scope.returned(true); }
    check(replacement->snapshot().traffic[3].completed==1);
    replacement.reset();check(!uu::MediaSendObserver::latestSnapshot(latest)); // Never fall back to old transport.
}
void dispatchObservations() {
    using Queue=uu::MediaDispatchQueue;
    std::deque<std::function<void()>> jobs;std::vector<unsigned> delivered;
    auto schedule=[&](std::function<void()> job){jobs.push_back(std::move(job));};
    auto observer=uu::MediaSendObserver::create();
    auto q=Queue::create([&](rtc::message_ptr p){
        delivered.push_back(p->stream);
        if(p->stream==1)std::this_thread::sleep_for(std::chrono::milliseconds(18));
    },schedule,{3,16384,2},observer->generation());
    check(q->enqueue(packet(1)) && q->enqueue(packet(2)) && q->enqueue(packet(3)));
    check(!q->enqueue(packet(4)) && jobs.size()==1); // Same overload and single-consumer policy.
    std::this_thread::sleep_for(std::chrono::milliseconds(18));
    auto job=std::move(jobs.front());jobs.pop_front();job();
    check((delivered==std::vector<unsigned>{1,2}) && jobs.size()==1); // Same batch/yield boundary.
    job=std::move(jobs.front());jobs.pop_front();job();
    check((delivered==std::vector<unsigned>{1,2,3}) && jobs.empty());
    const auto stats=q->snapshot();
    check(stats.generation==observer->generation() && stats.accepted==3 && stats.delivered==3);
    check(stats.queued==0 && stats.inFlight==0 && stats.highPackets==3 && stats.overflow==1);
#ifdef UU_STREAM_BOTTLENECK_STATS
    check(stats.timingAvailable && stats.waitSamples==3 && stats.waitGe16ms==3);
    check(stats.waitTotalUs>=54000 && stats.maxWaitUs>=18000);
    check(stats.callbackSamples==3 && stats.callbackGe16ms>=1 && stats.maxCallbackUs>=18000);
#else
    check(!stats.timingAvailable && stats.waitSamples==0 && stats.maxWaitUs==0 && stats.callbackSamples==0);
#endif
    check(q->enqueue(packet(5)));q->stop();
    job=std::move(jobs.front());jobs.pop_front();job();
    check(q->snapshot().cancelled==1 && delivered.size()==3);
    auto broken=Queue::create([](rtc::message_ptr){throw std::runtime_error("callback");},schedule,{3,16384,2});
    check(broken->enqueue(packet(6)) && broken->enqueue(packet(7)));
    job=std::move(jobs.front());jobs.pop_front();job();
    const auto failure=broken->snapshot();
    check(failure.stopped && failure.callbackFailures==1 && failure.delivered==0 && failure.cancelled==1);
#ifdef UU_STREAM_BOTTLENECK_STATS
    check(failure.callbackSamples==1); // Exceptions are measured once and still stop delivery.
#endif
    auto rejected=Queue::create([](rtc::message_ptr){},[](std::function<void()>){throw std::runtime_error("schedule");},{3,16384,2});
    rejected->enqueue(packet(8));
    check(rejected->snapshot().schedulingFailures==1 && rejected->snapshot().stopped);
    check(rejected->snapshot().generation!=stats.generation);

    uu::DecodeQueueObservation decode;uu::MediaSendSnapshot send;
    const auto unavailable=uu::streamBottleneckLine(1,2,3,false,Queue::Stats{},false,send,decode);
    check(unavailable.find("-md-av-0-")!=std::string::npos && unavailable.find("-send-av-0-")!=std::string::npos);
    auto maximum=stats;
    maximum.accepted=maximum.delivered=maximum.waitSamples=maximum.waitTotalUs=maximum.maxWaitUs=
        maximum.callbackSamples=maximum.callbackTotalUs=maximum.maxCallbackUs=std::numeric_limits<uint64_t>::max();
    maximum.generation=maximum.overflow=maximum.cancelled=maximum.callbackFailures=maximum.schedulingFailures=
        maximum.waitGe8ms=maximum.waitGe16ms=maximum.callbackGe8ms=maximum.callbackGe16ms=UINT64_MAX;
    maximum.queued=maximum.inFlight=maximum.highPackets=maximum.highBytes=std::numeric_limits<size_t>::max();
    decode.auCount=decode.auOversize=decode.highFrames=decode.highBytes=decode.gt16ms=decode.gt33ms=UINT64_MAX;
    decode.lastWaitMs=decode.maxWaitMs=decode.oldestWaitMs=std::numeric_limits<int>::max();
    decode.maxDecodeMs=std::numeric_limits<double>::infinity();
    for(auto &c:send.traffic) {
        c.started=c.completed=c.rejected=c.exceptions=c.outgoingStarted=std::numeric_limits<uint64_t>::max();
        c.wait=c.outgoing={UINT64_MAX,UINT64_MAX,UINT64_MAX,UINT64_MAX,UINT64_MAX};
    }
    send.generation=maximum.generation;
    const auto line=uu::streamBottleneckLine(UINT64_MAX,INT64_MAX,INT64_MAX,true,maximum,true,send,decode);
    check(line.size()<4096 && line.find("-match-1-")!=std::string::npos);
    check(line.find("-rtcp-n-")!=std::string::npos && line.find("-rtp_ef-n-")!=std::string::npos &&
        line.find("-rtp_af42-n-")!=std::string::npos && line.find("-other-n-")!=std::string::npos);
    check(line.size()>=6 && line.substr(line.size()-6)=="-end-1");
    ++send.generation;
    check(uu::streamBottleneckLine(1,2,3,true,stats,true,send,decode).find("-match-0-")!=std::string::npos);
}
}
int main() {sendObservations();dispatchObservations();}
