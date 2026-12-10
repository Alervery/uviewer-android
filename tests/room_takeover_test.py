"""Compile production room-join branches with an API recorder, never a live service."""
from pathlib import Path
import json
import subprocess
import sys

root=Path(__file__).resolve().parents[1]
out=Path(sys.argv[2]).absolute()
out.mkdir(parents=True,exist_ok=True)
fixture=json.loads((root/'tests/fixtures/room_join_busy_2002.json').read_text(encoding='utf-8'))
assert fixture['request']['body']=={'force_join':False}
assert fixture['response']['http_status']==400 and fixture['response']['body']['code']==2002
client=(root/'source/client.cpp').read_text(encoding='utf-8')
branches=client[client.index('} else if(e=="takeover-cancel")'):client.index('} else if(e=="cursor-capture")')]
tick=client[client.index('void Client::tickTakeover()'):client.index('void Client::handle(const Event &event)')]
tick=tick.replace('Client::','Harness::')
disconnect=client[client.index('void Client::disconnect() {'):]
assert 'takeoverConsent_.clear();' in disconnect[:240]
assert 'state_.takeoverDeviceId.clear();' in disconnect[:240]

source=r'''
#include "room_takeover.hpp"
#include "client_snapshot.hpp"
#include "microphone_session.hpp"
#include <cassert>
#include <deque>
#include <memory>
#include <mutex>
#include <iostream>
#include <algorithm>
using namespace uu;
static const Json fieldFixture=Json::parse(R"busyfixture(__BUSY_ROOM_FIXTURE_JSON__)busyfixture");
static const std::string busyMessage=fieldFixture["response"]["body"]["msg"].get<std::string>();
namespace uu {
static int64_t clockMs=42;
std::string percentEncode(const std::string &s){return s;}
int64_t monotonicMs(){return clockMs;}
}
static std::string roomSignalUrl(const Json &){return "wss://fixture.invalid";}
static std::vector<std::string> diagnosticEvents;
static void diagnostic(const char *event){diagnosticEvents.emplace_back(event);}
static size_t eventCount(const std::string &event){return std::count(diagnosticEvents.begin(),diagnosticEvents.end(),event);}
struct ApiRecorder {
    bool busy=true;
    long status=fieldFixture["response"]["http_status"].get<long>();
    int code=fieldFixture["response"]["body"]["code"].get<int>();
    std::string message=busyMessage;
    std::vector<Json> requests;
    Json request(const std::string &method,const std::string &path,const Json &body){
        assert(method=="POST" && path.find("/api/v1/room/join/by_device/")==0);
        requests.push_back(body);
        if(busy)throw ApiError(status,code,message);
        return {{"token","fixture"},{"publisher_platform",2}};
    }
};
struct SignalSocket {
    explicit SignalSocket(bool &){}
    void open(const std::string &,const std::string &){}
};
struct Inbox {
    std::mutex mutex;
    std::deque<int> events;
    size_t peerCallbackHighWater=0,dataChannelHighWater=0,peerCallbackRejected=0,dataChannelRejected=0;
};
struct Harness {
    RoomTakeoverConsent takeoverConsent_;
    std::shared_ptr<ApiRecorder> api_=std::make_shared<ApiRecorder>();
    std::shared_ptr<Inbox> inbox_=std::make_shared<Inbox>();
    std::unique_ptr<SignalSocket> socket_;
    Snapshot state_;
    std::mutex stateMutex_;
    MicrophoneSession microphoneSession_;
    bool desktopFollowAfterConnect_=false;
    bool reconnectArmed_=false,cancel_=false,microphoneOffer_=true,microphoneAutomatic_=true,macMouseHost_=false;
    int reconnectAttempts_=0;
    int64_t reconnectAt_=0,lastPacket_=0,connectionAttemptStartedAt_=0,deadline_=0;
    std::string connectedDeviceId_;
    void disconnect(){takeoverConsent_.clear();state_.takeoverDeviceId.clear();}
    void setMicrophoneState(const char *){}
    void setState(const char *stage,const std::string &detail){state_.stage=stage;state_.detail=detail;}
    void tickTakeover();
    void handle(const std::string &e,Json data){if(false){
''' + branches + r'''
    }}
};
''' + tick + r'''
static Json target(const std::string &id){return {{"deviceId",id}};}
static Json confirmation(const Harness &h){return {{"deviceId",h.state_.takeoverDeviceId},{"revision",h.state_.takeoverRevision}};}
int main(){
    Harness normal;normal.api_->busy=false;normal.handle("connect",target("A"));
    assert(normal.api_->requests.size()==1 && !normal.api_->requests[0]["force_join"].get<bool>());
    assert(normal.state_.stage=="signaling" && normal.state_.takeoverDeviceId.empty());
    assert(eventCount("room-join-request-normal-force-0")==1 && eventCount("room-join-request-takeover-force-1")==0);

    Harness h;h.handle("connect",target("A"));
    assert(h.state_.stage=="takeover" && h.state_.takeoverDeviceId=="A" && !h.reconnectArmed_);
    assert(h.api_->requests.size()==1 && !h.api_->requests[0]["force_join"].get<bool>());
    assert(eventCount("room-takeover-confirmation-accepted")==0);
    auto permit=confirmation(h);h.api_->busy=false;h.handle("takeover-connect",permit);
    assert(h.api_->requests.size()==2 && h.api_->requests[1]["force_join"].get<bool>());
    assert(h.state_.stage=="signaling" && h.state_.takeoverDeviceId.empty());
    assert(eventCount("room-takeover-confirmation-accepted")==1 && eventCount("room-join-request-takeover-force-1")==1);
    h.handle("takeover-connect",permit);assert(h.api_->requests.size()==2);
    // Automatic recovery after a successful takeover goes back to non-forced join.
    h.handle("retry-connect",target("A"));
    assert(h.api_->requests.size()==3 && !h.api_->requests.back()["force_join"].get<bool>());
    assert(eventCount("room-join-request-retry-force-0")==1);

    Harness canceled;canceled.handle("connect",target("A"));auto old=confirmation(canceled);
    canceled.handle("takeover-cancel",old);canceled.handle("takeover-connect",old);
    assert(canceled.api_->requests.size()==1 && canceled.state_.stage=="idle");
    assert(eventCount("room-takeover-cancelled")==1);
    canceled.handle("connect",target("A"));canceled.handle("takeover-connect",old);
    assert(canceled.api_->requests.size()==2 && canceled.state_.stage=="takeover");

    Harness changed;changed.handle("connect",target("A"));auto wrongTarget=confirmation(changed);
    changed.handle("connect",target("B"));auto current=confirmation(changed);
    changed.handle("takeover-connect",wrongTarget);changed.handle("takeover-cancel",wrongTarget);
    assert(changed.api_->requests.size()==2 && changed.state_.takeoverDeviceId=="B");
    changed.api_->busy=false;changed.handle("takeover-connect",current);
    assert(changed.api_->requests.size()==3 && changed.api_->requests.back()["force_join"].get<bool>());

    Harness retry;retry.reconnectArmed_=true;
    try{retry.handle("retry-connect",target("A"));assert(false);}catch(const ApiError &e){assert(e.code()==2002 && e.httpStatus()==400);}
    assert(retry.state_.takeoverDeviceId.empty() && !retry.api_->requests.back()["force_join"].get<bool>());

    for(long status:{401L,500L}){
        Harness denied;denied.api_->status=status;
        try{denied.handle("connect",target("A"));assert(false);}catch(const ApiError &){}
        assert(denied.state_.takeoverDeviceId.empty() && denied.api_->requests.size()==1);
    }
    for(int code:{0,-1}){
        Harness invalid;invalid.api_->code=code;
        try{invalid.handle("connect",target("A"));assert(false);}catch(const ApiError &){}
        assert(invalid.state_.takeoverDeviceId.empty() && invalid.api_->requests.size()==1);
    }
    for(const std::string message:{std::string("Device is being controlled"),std::string("服务端已更换占用提示")}){
        Harness localized;localized.api_->message=message;
        localized.handle("connect",target("A"));
        assert(localized.state_.stage=="takeover" && localized.api_->requests.size()==1);
        assert(!localized.api_->requests[0]["force_join"].get<bool>());
    }
    for(const std::string message:{busyMessage,std::string("该设备正在被远控，无法发起连接。\n")}){
        Harness compatible;compatible.api_->status=200;compatible.api_->code=98765;compatible.api_->message=message;
        compatible.handle("connect",target("A"));assert(compatible.state_.stage=="takeover");
    }
    Harness unknown;unknown.api_->code=98765;unknown.api_->message="服务端已更换占用提示";
    try{unknown.handle("connect",target("A"));assert(false);}catch(const ApiError &){}
    assert(unknown.state_.takeoverDeviceId.empty() && unknown.api_->requests.size()==1);
    Harness other;other.api_->code=40301;other.api_->message="远控权限不足";
    try{other.handle("connect",target("A"));assert(false);}catch(const ApiError &){}
    assert(other.state_.takeoverDeviceId.empty() && other.api_->requests.size()==1);
    Harness forbidden;forbidden.api_->status=403;forbidden.api_->message="没有控制此设备的权限";
    try{forbidden.handle("connect",target("A"));assert(false);}catch(const ApiError &){}
    assert(forbidden.state_.takeoverDeviceId.empty() && forbidden.api_->requests.size()==1);
    // A backend may use HTTP403 for room occupancy. The exact business
    // message still requires explicit confirmation, never automatic force.
    Harness busy403;busy403.api_->status=403;busy403.handle("connect",target("A"));
    assert(busy403.state_.stage=="takeover" && busy403.api_->requests.size()==1);
    auto permit403=confirmation(busy403);busy403.api_->busy=false;
    busy403.handle("takeover-connect",permit403);
    assert(busy403.api_->requests.size()==2 && busy403.api_->requests.back()["force_join"].get<bool>());

    Harness forcedFailure;forcedFailure.handle("connect",target("A"));auto one=confirmation(forcedFailure);
    try{forcedFailure.handle("takeover-connect",one);assert(false);}catch(const ApiError &){}
    forcedFailure.handle("takeover-connect",one);
    assert(forcedFailure.api_->requests.size()==2 && forcedFailure.state_.takeoverDeviceId.empty());
    Harness expired;expired.handle("connect",target("A"));auto timeout=confirmation(expired);
    uu::clockMs+=RoomTakeoverConsent::lifetimeMs;
    expired.handle("takeover-connect",timeout);assert(expired.api_->requests.size()==1);
    expired.tickTakeover();assert(expired.state_.stage=="idle" && expired.state_.takeoverDeviceId.empty());
    assert(eventCount("room-takeover-confirmation-expired")==1);
    expired.handle("takeover-connect",timeout);assert(expired.api_->requests.size()==1);
    std::cout<<"production room join, explicit one-use takeover, cancellation and recovery boundaries passed\n";
}
'''
source=source.replace('__BUSY_ROOM_FIXTURE_JSON__',json.dumps(fixture,ensure_ascii=False))
source_path=out/'room-takeover.cpp'
source_path.write_text(source,encoding='utf-8')
compiler=sys.argv[1]
msvc=Path(compiler).name.lower() in ('cl','cl.exe')
exe=out/('room-takeover.exe' if msvc else 'room-takeover')
includes=[root/'include',root/'external/json/include']
if msvc:
    command=[compiler,'/nologo','/std:c++17','/EHsc','/utf-8','/UNDEBUG',*(f'/I{p}' for p in includes),str(source_path),f'/Fe{exe}']
else:
    command=[compiler,'-std=c++17','-pthread','-UNDEBUG',*(f'-I{p}' for p in includes),str(source_path),'-o',str(exe)]
subprocess.run(command,cwd=out,check=True)
subprocess.run([str(exe)],cwd=out,check=True)
