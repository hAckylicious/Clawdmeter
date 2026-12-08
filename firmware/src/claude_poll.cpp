// firmware/src/claude_poll.cpp
#include "claude_poll.h"
#include "claude_oauth.h"
#include "https.h"
#include "poll_validation.h"
#include <math.h>
#include <string.h>
#include <time.h>

static const char* API_URL = "https://api.anthropic.com/v1/messages";

// max_tokens=1 — this call exists solely to harvest the response headers,
// not for the completion itself.
static const char* API_BODY =
    "{\"model\":\"claude-haiku-4-5-20251001\",\"max_tokens\":1,"
    "\"messages\":[{\"role\":\"user\",\"content\":\"hi\"}]}";

// Headers captured from the response, in this exact order — code below
// indexes HttpsResult::header_values positionally, so this order and the
// enum below must stay in lockstep.
static const std::vector<String> CAPTURE_HEADERS = {
    "anthropic-ratelimit-unified-5h-utilization",   // 0
    "anthropic-ratelimit-unified-5h-reset",         // 1
    "anthropic-ratelimit-unified-7d-utilization",   // 2
    "anthropic-ratelimit-unified-7d-reset",         // 3
    "anthropic-ratelimit-unified-5h-status",        // 4
    "anthropic-ratelimit-unified-overage-utilization", // 5
    "anthropic-ratelimit-unified-overage-reset",    // 6
    "anthropic-ratelimit-unified-status",           // 7
};
enum {
    IDX_5H_UTIL = 0,
    IDX_5H_RESET,
    IDX_7D_UTIL,
    IDX_7D_RESET,
    IDX_5H_STATUS,
    IDX_OVERAGE_UTIL,
    IDX_OVERAGE_RESET,
    IDX_STATUS,
};
static uint32_t retry_ms = 10000;

// --- header -> field helpers (mirrors poll_api's pct()/reset_minutes()) ---

// Reset header (unix epoch seconds, e.g. "1731500000") -> minutes from now,
// clamped to >= 0. Malformed/empty/non-positive -> 0.
static int minutes_until(const String& reset_ts) {
    if (!reset_ts.length()) return 0;
    double reset = strtod(reset_ts.c_str(), nullptr);
    if (reset <= 0) return 0;
    double mins = (reset - (double)time(nullptr)) / 60.0;
    return mins > 0 ? (int)lround(mins) : 0;
}

static void set_status(char* dst, size_t dst_size, const String& s) {
    strlcpy(dst, s.length() ? s.c_str() : "unknown", dst_size);
}

// allow_retry guards the single 401-refresh-retry against unbounded
// recursion (a second consecutive 401 returns false rather than looping).
static bool do_poll(UsageData& out, bool allow_retry) {
    if (!claude_oauth_ensure_fresh()) return false;
    String tok = claude_oauth_access_token();

    std::vector<std::pair<String, String>> headers = {
        {"anthropic-version", "2023-06-01"},
        {"anthropic-beta", "oauth-2025-04-20"},
        {"Content-Type", "application/json"},
        {"User-Agent", "claude-code/2.1.5"},
        {"Authorization", "Bearer " + tok},
    };

    HttpsResult r = https_post_json(API_URL, headers, API_BODY, CAPTURE_HEADERS);
    if (r.status > 0) retry_ms = 60000;  // no fast retry for 429/5xx/bad headers

    if (r.status == 401) {
        if (!allow_retry) return false;
        if (!claude_oauth_refresh()) return false;
        return do_poll(out, /*allow_retry=*/false);
    }
    if (!poll_validation::usable_status(r.status) || r.header_values.size() != CAPTURE_HEADERS.size()) return false;

    // Bad/error responses must not turn missing headers into fake 0% usage.
    // 429 may carry real usage; only 2xx confirms that a request was allowed.
    const String& util5h = r.header_values[IDX_5H_UTIL];
    out.limits = {};

    if (util5h.length()) {
        // Pro/Max: rolling 5h + 7d windows.
        float session = 0, weekly = 0;
        if (!poll_validation::fraction(util5h.c_str(), session) ||
            !poll_validation::fraction(r.header_values[IDX_7D_UTIL].c_str(), weekly)) return false;
        out.session_pct = (float)lroundf(session);
        out.session_reset_mins = minutes_until(r.header_values[IDX_5H_RESET]);
        out.weekly_pct = (float)lroundf(weekly);
        out.weekly_reset_mins = minutes_until(r.header_values[IDX_7D_RESET]);
        set_status(out.status, sizeof(out.status), r.header_values[IDX_5H_STATUS]);
        out.enterprise = false;
        int64_t session_reset = 0, weekly_reset = 0;
        out.limits.valid = poll_validation::reset_epoch(r.header_values[IDX_5H_RESET].c_str(), session_reset) &&
                           poll_validation::reset_epoch(r.header_values[IDX_7D_RESET].c_str(), weekly_reset);
        out.limits.observed_at = (int64_t)time(nullptr);
        out.limits.request_allowed = r.status >= 200 && r.status < 300;
        out.limits.session = {session, session_reset};
        out.limits.weekly = {weekly, weekly_reset};
    } else {
        // Enterprise/overage: single spending-limit window.
        float overage = 0;
        if (!poll_validation::fraction(r.header_values[IDX_OVERAGE_UTIL].c_str(), overage)) return false;
        out.session_pct = (float)lroundf(overage);
        out.session_reset_mins = minutes_until(r.header_values[IDX_OVERAGE_RESET]);
        out.weekly_pct = 0.0f;
        out.weekly_reset_mins = 0;
        set_status(out.status, sizeof(out.status), r.header_values[IDX_STATUS]);
        out.enterprise = true;
    }

    // Billing-period derivation left minimal for v1 (see task brief) — the
    // board doesn't yet compute the Enterprise time_pct/reset_date the
    // daemon's _billing_period_info() does.
    out.time_pct = 0;
    out.period_days = 30;
    out.reset_date[0] = '\0';

    // Not provided by this call; defaults match usage_payload_parse().
    out.chime = false;
    out.clock_epoch = 0;
    out.clock_fmt = 24;

    out.ok = true;
    out.valid = true;
    return true;
}

bool claude_poll(UsageData& out) {
    retry_ms = 10000;
    return do_poll(out, /*allow_retry=*/true);
}

uint32_t claude_poll_retry_ms() { return retry_ms; }
