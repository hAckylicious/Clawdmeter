#pragma once
#include "notice.h"
#include "usage_limits.h"

enum class SoundTestResult { Queued, Disabled, Quiet, Unavailable, Busy, LowMemory, Invalid };
void notifications_init(void);  // also reset on explicit account change
void notifications_boot_once(void);  // once per boot, no retry after mute/busy/failure
void notifications_on_usage(const UsageLimits& limits);
void notifications_tick(void);
SoundTestResult notifications_test(Notice kind);  // synthetic/manual, no account call
const char* notifications_test_message(SoundTestResult result);
