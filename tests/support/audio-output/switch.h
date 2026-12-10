#pragma once
#include <cstdint>
using Result=uint32_t;
using s32=int32_t;
enum AudioTarget{AudioTarget_Invalid,AudioTarget_Speaker,AudioTarget_Headphone,AudioTarget_Tv,
                 AudioTarget_UsbOutputDevice,AudioTarget_Bluetooth};
#define R_FAILED(rc) ((rc)!=0)
#define R_SUCCEEDED(rc) ((rc)==0)
Result audctlInitialize();
void audctlExit();
Result audctlGetDefaultTarget(AudioTarget *);
Result audctlGetActiveOutputTarget(AudioTarget *);
Result audctlSetDefaultTarget(AudioTarget,uint64_t,uint64_t);
Result audctlSetOutputTarget(AudioTarget);
Result audctlGetTargetVolume(s32 *,AudioTarget);
Result audctlGetTargetVolumeMin(s32 *);
Result audctlGetTargetVolumeMax(s32 *);
Result audctlSetTargetVolume(AudioTarget,s32);
Result audctlSetTargetMute(AudioTarget,bool);
Result audctlIsTargetMute(bool *,AudioTarget);
