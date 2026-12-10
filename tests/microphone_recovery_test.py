"""Compile the production microphone lifecycle with a mock host and clock."""
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
out = Path(sys.argv[2]).absolute()
out.mkdir(parents=True, exist_ok=True)
client = (root / 'source/client.cpp').read_text(encoding='utf-8')
header = (root / 'include/client.hpp').read_text(encoding='utf-8')
methods = client[client.index('void Client::setMicrophoneState('):client.index('void Client::run()')]
methods = methods.replace('Client::', 'Harness::')
fields = header[header.index('    HeadsetCapture microphone_;'):header.index('    Json remote_, ice_;')]
fields = fields.replace('HeadsetCapture microphone_;', 'Capture microphone_;')
start = client.index('    } else if(e=="microphone-enable"){')
end = client.index('    } else if(e=="control-channel-state")', start)
handlers = client[start:end].replace('} else if', 'if', 1) + '\n    }'
channel_start = client.index('    } else if(e=="text-channel-state")')
channel_end = client.index('    } else if(e=="microphone-settings")', channel_start)
channel_handler = client[channel_start:channel_end].replace('} else if', 'if', 1) + '\n    }'

source = r'''
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "protocol.hpp"
#include "client_snapshot.hpp"
#include "microphone_session.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <vector>
using namespace uu;
static int64_t clockMs=100;
namespace uu {
int64_t monotonicMs(){return clockMs;}
Bytes microphonePolicyRpc(uint64_t,bool enabled){return {uint8_t(enabled)};}
}
void diagnostic(const char*){}
namespace rtc {struct FrameInfo{uint32_t stamp;explicit FrameInfo(uint32_t value):stamp(value){}};}
struct Channel {
    bool fail=false,open=true;
    std::vector<bool> policies;
    bool isOpen()const{return open;}
    size_t bufferedAmount()const{return 0;}
    void send(const std::byte *data,size_t size){
        if(fail)throw std::runtime_error("host busy");
        assert(size==1);policies.push_back(data[0]!=std::byte{0});
    }
};
struct Track {
    bool open=true;
    unsigned packets=0;
    std::vector<uint32_t> timestamps;
    bool isOpen()const{return open;}
    void sendFrame(const std::byte*,size_t,rtc::FrameInfo info){++packets;timestamps.push_back(info.stamp);}
};
struct Capture {
    bool running=false,failPump=false;
    unsigned starts=0,stops=0,pumps=0;
    bool active()const{return running;}
    bool start(){++starts;running=true;return true;}
    void stop(){if(running)++stops;running=false;}
    int level()const{return running?45:0;}
    uint64_t routeRevision()const{return starts+stops;}
    template<class Send> bool pump(Send send){
        ++pumps;if(failPump)return false;
        const uint8_t frame[]={1,2,3};return send(frame,sizeof frame);
    }
};
struct Harness {
    Snapshot state_;
    std::mutex stateMutex_;
    std::atomic<bool> stop_{false};
    bool cancel_=false;
    uint64_t nextQualityRpc_=1;
    int64_t peerRecoveryDeadline_=0;
    std::map<std::string,std::shared_ptr<Channel>> channels_{{"TEXT_DATA_CHANNEL",std::make_shared<Channel>()}};
    std::shared_ptr<Track> audio_=std::make_shared<Track>();
    bool isStreaming()const{return state_.streaming;}
''' + fields + '\nvoid handle(const std::string &e,const Json &data=Json(uint64_t(0))){' + handlers + '\n}\nvoid channelState(const Json &data){const std::string e="text-channel-state";' + channel_handler + '\n}\n};\n' + methods + r'''
void enable(Harness &h){
    h.state_.streaming=true;h.microphoneCompatible_=true;
    h.handle("microphone-enable",h.microphoneStopEpoch_.load());h.tickMicrophone();
    assert(h.microphonePending_ && !h.microphone_.active());
    h.acknowledgeMicrophone(h.microphonePending_->id,0);
    clockMs+=10;h.tickMicrophone();
    assert(h.microphone_.active() && h.microphone_.starts==1);
}
int main(){
    Harness h;enable(h);
    for(int n=0;n<16;++n){
        const auto before=h.audio_->packets;
        h.handle("microphone-host-closed");
        assert(h.microphoneHostRefresh_ && h.microphone_.active() && h.microphoneSession_.wanted());
        h.handle("microphone-host-closed");
        clockMs+=251;h.tickMicrophone();
        assert(h.microphonePending_ && h.microphone_.starts==1 && h.microphone_.stops==0);
        assert(h.audio_->packets>before && h.state_.microphoneActive);
        const auto request=h.microphonePending_->id;
        h.handle("microphone-host-closed");assert(h.microphonePending_->id==request);
        clockMs+=10;h.tickMicrophone();
        assert(h.microphone_.active() && h.audio_->packets>before+1);
        h.acknowledgeMicrophone(request,0);
        assert(!h.microphoneHostRefresh_ && !h.microphonePending_ && h.microphone_.starts==1);
        assert(h.state_.microphoneRouteRevision==1);
    }
    // Missing host ACK must retain capture and retry at a bounded rate.
    h.handle("microphone-host-closed");clockMs+=5001;h.tickMicrophone();
    const auto timedOut=h.microphonePending_->id;
    clockMs+=9001;h.tickMicrophone();
    assert(h.microphone_.active() && h.microphone_.stops==0 && !h.microphonePending_);
    h.acknowledgeMicrophone(timedOut,0);assert(h.microphoneHostRefresh_);
    clockMs+=5001;h.tickMicrophone();h.acknowledgeMicrophone(h.microphonePending_->id,0);
    auto channel=h.channels_.at("TEXT_DATA_CHANNEL");
    h.handle("microphone-host-closed");channel->fail=true;clockMs+=5001;h.tickMicrophone();
    assert(h.microphone_.active() && h.microphone_.stops==0);
    channel->fail=false;clockMs+=5001;h.tickMicrophone();
    h.acknowledgeMicrophone(h.microphonePending_->id,0);
    assert(std::count(channel->policies.begin(),channel->policies.end(),false)==0);
    // Reopening the policy channel preserves both capture and its sample clock.
    channel->open=false;h.channelState(false);clockMs+=10;h.tickMicrophone();
    assert(h.microphone_.active() && !h.microphonePending_);
    channel->open=true;h.channelState(true);clockMs+=5001;h.tickMicrophone();
    h.acknowledgeMicrophone(h.microphonePending_->id,0);
    assert(h.microphone_.starts==1 && h.microphone_.stops==0);
    for(size_t i=1;i<h.audio_->timestamps.size();++i)
        assert(h.audio_->timestamps[i]-h.audio_->timestamps[i-1]==960);
    // A manual stop cancels pending recovery and rejects late ACKs.
    h.handle("microphone-host-closed");clockMs+=5001;h.tickMicrophone();
    const auto canceled=h.microphonePending_->id;
    h.microphoneStopEpoch_.fetch_add(1);h.handle("microphone-stop");
    assert(!h.microphone_.active() && !h.microphoneSession_.wanted());
    h.acknowledgeMicrophone(canceled,0);h.handle("microphone-host-closed");
    const auto requests=channel->policies.size();clockMs+=120000;h.tickMicrophone();
    assert(h.microphone_.starts==1 && h.microphone_.stops==1 && channel->policies.size()==requests);
    // Local capture failures still release and reopen the recorder.
    Harness local;enable(local);local.microphone_.failPump=true;clockMs+=10;local.tickMicrophone();
    assert(!local.microphone_.active() && local.microphoneSession_.wanted());
    local.microphone_.failPump=false;clockMs+=5001;local.tickMicrophone();
    local.acknowledgeMicrophone(local.microphonePending_->id,0);
    assert(local.microphone_.active() && local.microphone_.starts==2);
    // A host rejection and Switch focus loss stop capture.
    local.handle("microphone-host-closed");clockMs+=5001;local.tickMicrophone();
    local.acknowledgeMicrophone(local.microphonePending_->id,1);
    assert(!local.microphone_.active() && !local.microphoneSession_.wanted());
    Harness focus;enable(focus);
    focus.microphoneForeground_=false;focus.microphoneStopEpoch_.fetch_add(1);
    focus.handle("microphone-focus",false);
    assert(!focus.microphone_.active() && focus.microphoneSession_.wanted());
    std::cout<<"production microphone recovery, continuous capture and stop boundaries passed\n";
}
'''
source_path = out / 'microphone-recovery.cpp'
source_path.write_text(source, encoding='utf-8')
compiler = sys.argv[1]
executable = out / ('microphone-recovery.exe' if Path(compiler).name.lower() in ('cl','cl.exe') else 'microphone-recovery')
includes = [root / 'include', root / 'external/json/include']
if Path(compiler).name.lower() in ('cl','cl.exe'):
    command = [compiler, '/nologo', '/std:c++17', '/EHsc', '/utf-8', '/UNDEBUG', *(f'/I{p}' for p in includes), str(source_path), f'/Fe{executable}']
else:
    command = [compiler, '-std=c++17', '-pthread', '-UNDEBUG', *(f'-I{p}' for p in includes), str(source_path), '-o', str(executable)]
subprocess.run(command, cwd=out, check=True)
subprocess.run([str(executable)], cwd=out, check=True)
