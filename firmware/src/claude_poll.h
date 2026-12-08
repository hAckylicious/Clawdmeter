// firmware/src/claude_poll.h
//
// Polls api.anthropic.com/v1/messages with a minimal (max_tokens=1) request
// solely to harvest the anthropic-ratelimit-* response headers Anthropic
// attaches to every /v1/messages call, and maps them into a UsageData —
// the board's own on-device replacement for the host daemon's poll_api()
// (see daemon/claude_usage_daemon.py::poll_api).
#pragma once
#include "data.h"

// Polls the API and fills `out` on success. Returns false if:
//  - the board has no fresh/refreshable OAuth login
//    (claude_oauth_ensure_fresh() fails),
//  - the HTTPS request itself failed (DNS/TLS/connect — status <= 0), or
//  - the response is a 401 that survives one refresh-and-retry attempt.
// Only 2xx/429 with valid utilization headers are accepted. Missing/bad
// reset epochs disable alert metadata, not the utilization display. Enterprise
// usage still displays but does not drive Pro/Max window notifications.
bool claude_poll(UsageData& out);
uint32_t claude_poll_retry_ms();  // transport 10s; HTTP errors/bad headers 60s
