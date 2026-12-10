#pragma once
#include <cstdint>
using Result=uint32_t;
using u32=uint32_t;
#define R_FAILED(rc) ((rc)!=0)
#define R_SUCCEEDED(rc) ((rc)==0)
enum PcmFormat{PcmFormat_Int16=2};
struct AudioInBuffer{AudioInBuffer *next;void *buffer;uint64_t buffer_size,data_size,data_offset;};
Result audctlInitialize();
void audctlExit();
Result audctlSetInputTargetForceEnabled(bool);
Result audinInitialize();
void audinExit();
Result audinStartAudioIn();
Result audinStopAudioIn();
u32 audinGetChannelCount();
u32 audinGetSampleRate();
PcmFormat audinGetPcmFormat();
Result audinAppendAudioInBuffer(AudioInBuffer *);
Result audinGetReleasedAudioInBuffer(AudioInBuffer **,u32 *);
