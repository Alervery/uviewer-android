#pragma once
#include <cstdint>
struct OpusEncoder{};
constexpr int OPUS_APPLICATION_VOIP=2048,OPUS_OK=0;
#define OPUS_SET_BITRATE(value) 4002,value
#define OPUS_SET_COMPLEXITY(value) 4010,value
#define OPUS_SET_DTX(value) 4016,value
OpusEncoder *opus_encoder_create(int,int,int,int *);
void opus_encoder_destroy(OpusEncoder *);
int opus_encoder_ctl(OpusEncoder *,int,...);
int opus_encode(OpusEncoder *,const int16_t *,int,uint8_t *,int);
