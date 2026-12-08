#pragma once
#include <stdint.h>

enum class Notice : uint8_t { None, NearFull, Available, Login, Boot };

enum class SoundRequestResult : uint8_t { Queued, Unavailable, Busy, LowMemory, Invalid };
