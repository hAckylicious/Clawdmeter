#pragma once
#include <stdlib.h>
static constexpr int MALLOC_CAP_SPIRAM = 1;
static constexpr int MALLOC_CAP_INTERNAL = 2;
static constexpr int MALLOC_CAP_8BIT = 4;
inline void* heap_caps_malloc(size_t size, int) { return malloc(size); }
