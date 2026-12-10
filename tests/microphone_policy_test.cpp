#include "quality_rpc.hpp"
#include <algorithm>
#include <stdexcept>

namespace {
void require(bool ok){if(!ok)throw std::runtime_error("microphone policy assertion failed");}
}

int main(){
    // gv_pb descriptor: Main21, request header id 42, field21 with policy=1.
    const uu::Bytes requestTail={0xaa,0x01,0x09,0x0a,0x02,0x08,0x2a,0xaa,0x01,0x02,0x08,0x01};
    auto open=uu::microphonePolicyRpc(42,true);
    require(open.size()>=requestTail.size() &&
        std::equal(requestTail.rbegin(),requestTail.rend(),open.rbegin()));
    auto close=uu::microphonePolicyRpc(42,false);
    require(close.size()==open.size() && close.back()==0 &&
        std::equal(open.begin()+open.size()-requestTail.size(),open.end()-1,
                   close.begin()+close.size()-requestTail.size()));
    // Empty response body is success (proto3 default error_code=0).
    const uu::Bytes ok={0xb2,0x01,0x07,0x0a,0x02,0x08,0x2a,0x8a,0x01,0x00};
    auto reply=uu::parseMicrophonePolicyAck(ok.data(),ok.size());
    require(reply && reply->requestId==42 && reply->errorCode==0);
    const uu::Bytes denied={0xb2,0x01,0x09,0x0a,0x02,0x08,0x2b,0x8a,0x01,0x02,0x08,0x01};
    reply=uu::parseMicrophonePolicyAck(denied.data(),denied.size());
    require(reply && reply->requestId==43 && reply->errorCode==1);
    require(!uu::parseMicrophonePolicyAck(denied.data(),denied.size()-1));
    const uu::Bytes otherRpc={0xb2,0x01,0x06,0x0a,0x02,0x08,0x2a,0x32,0x00};
    require(!uu::parseMicrophonePolicyAck(otherRpc.data(),otherRpc.size()));
    const uu::Bytes duplicates={0xb2,0x01,0x0a,0x0a,0x02,0x08,0x2a,0x8a,0x01,0x00,0x8a,0x01,0x00};
    require(!uu::parseMicrophonePolicyAck(duplicates.data(),duplicates.size()));
    const uu::Bytes closed={0x1a,0x02,0x08,0x18},opened={0x1a,0x02,0x08,0x17};
    require(uu::isMicrophoneClosedEvent(closed.data(),closed.size()));
    require(!uu::isMicrophoneClosedEvent(opened.data(),opened.size()));
    require(!uu::isMicrophoneClosedEvent(closed.data(),closed.size()-1));
}
