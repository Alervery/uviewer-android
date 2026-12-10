#pragma once
#include "api_error.hpp"
#include <cstdint>
#include <string>

namespace uu {
inline bool roomIsControlled(const ApiError &error){
    // This classifier is used only for POST room/join/by_device. The owned,
    // already-controlled target returned HTTP400/code2002 in the field. The
    // business signal is stable even when the server localizes its message.
    if(error.httpStatus()<200 || error.httpStatus()>=500 ||
       error.httpStatus()==401 ||
       error.code()==0 || error.code()==-1)return false;
    if(error.httpStatus()==400 && error.code()==2002)return true;
    auto message=std::string(error.what());
    while(!message.empty() && (message.back()==' ' || message.back()=='\n' || message.back()=='\r'))message.pop_back();
    const std::string fullStop="。";
    if(message.size()>=fullStop.size() && message.compare(message.size()-fullStop.size(),fullStop.size(),fullStop)==0)
        message.resize(message.size()-fullStop.size());
    // Conservative compatibility for other, unverified business codes: only
    // complete known messages, never a substring such as "remote control".
    return message=="被控端正在被远控中，无法发起连接" ||
           message=="该设备正在被远控，无法发起连接";
}

// A local, one-use consent bound to the failed target and prompt revision.
// It is never saved and cannot be carried into automatic reconnection.
class RoomTakeoverConsent {
    std::string device_;
    uint64_t revision_=0;
    int64_t expiresAt_=0;
  public:
    static constexpr int64_t lifetimeMs=60000;
    void clear(){if(!device_.empty()){device_.clear();++revision_;}expiresAt_=0;}
    bool offer(const std::string &device,const ApiError &error,int64_t now){
        clear();
        if(device.empty() || device.size()>256 || !roomIsControlled(error))return false;
        device_=device;expiresAt_=now+lifetimeMs;++revision_;return true;
    }
    const std::string &device()const noexcept{return device_;}
    uint64_t revision()const noexcept{return revision_;}
    bool consume(const std::string &device,uint64_t revision,int64_t now){
        if(device_.empty() || device_!=device || revision_!=revision || now>=expiresAt_)return false;
        clear();return true;
    }
    bool expire(int64_t now){
        if(device_.empty() || now<expiresAt_)return false;
        clear();return true;
    }
};
} // namespace uu
