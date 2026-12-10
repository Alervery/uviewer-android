#pragma once
#include <cstdlib>
// This test checks capture ownership, not the platform's DMA alignment.
inline void *memalign(size_t,size_t bytes){return std::malloc(bytes);}
