#ifdef NDEBUG
#error "Native tests require -UNDEBUG."
#endif
#include "../src/claude_poll.h"
#include "../src/https.h"
#include <assert.h>
#include <stdio.h>
#include <initializer_list>

uint32_t fake_ms = 0;
static std::vector<HttpsResult> replies;
static size_t requests = 0;
static int refreshes = 0;
static bool fresh = true, refresh_ok = true;
bool claude_oauth_ensure_fresh() { return fresh; }
bool claude_oauth_refresh() { ++refreshes; return refresh_ok; }
String claude_oauth_access_token() { return "synthetic-fixture"; }  // never a real credential
HttpsResult https_post_json(const char*, const std::vector<std::pair<String,String>>&,
                            const String&, const std::vector<String>& names) {
    assert(names.size() == 8 && requests < replies.size());
    return replies[requests++];  // no network implementation is linked
}

static HttpsResult reply(int status, const char* session = "0.899", const char* weekly = "0.5") {
    return {status, "", {session, "1796684400", weekly, "1797200000", "allowed", "", "", "allowed"}};
}
static void setup(std::initializer_list<HttpsResult> responses) {
    replies = responses; requests = 0; refreshes = 0; fresh = refresh_ok = true;
}
int main() {
    UsageData out{};
    setup({reply(200)});
    assert(claude_poll(out) && out.valid && out.limits.valid);
    assert(out.session_pct == 90 && out.limits.session.percent < 90);  // exact alert threshold, rounded UI
    assert(out.limits.session.reset_at == 1796684400 && out.limits.request_allowed);
    for (int code : {-1, 301, 400, 403, 500, 503}) {
        setup({reply(code)}); out = {};
        assert(!claude_poll(out) && !out.valid && !out.limits.valid);
        assert(claude_poll_retry_ms() == (code < 0 ? 10000 : 60000));
    }
    setup({reply(429, "1")}); out = {};
    assert(claude_poll(out) && out.limits.valid && !out.limits.request_allowed);
    for (const char* bad : {"", "nan", "inf", "-0.1", "0.9bad"}) {
        setup({reply(200, bad)}); out = {};
        assert(!claude_poll(out) && !out.valid);
    }
    setup({reply(200, "0.5", "")}); out = {};
    assert(!claude_poll(out));  // missing weekly utilization cannot invent 0%
    auto missing_reset = reply(200);
    missing_reset.header_values[1] = "";
    setup({missing_reset}); out = {};
    assert(claude_poll(out) && out.valid && !out.limits.valid);
    auto short_headers = reply(200); short_headers.header_values.clear();
    setup({short_headers}); out = {};
    assert(!claude_poll(out));
    auto enterprise = reply(200, ""); enterprise.header_values[5] = "0.6";
    setup({enterprise}); out = {};
    assert(claude_poll(out) && out.enterprise && out.session_pct == 60 && !out.limits.valid);
    setup({reply(401), reply(200)}); out = {};
    assert(claude_poll(out) && requests == 2 && refreshes == 1);
    setup({reply(401), reply(401)}); out = {};
    assert(!claude_poll(out) && requests == 2 && refreshes == 1);
    setup({reply(401)}); refresh_ok = false; out = {};
    assert(!claude_poll(out) && requests == 1 && refreshes == 1);
    setup({}); fresh = false; out = {};
    assert(!claude_poll(out) && requests == 0);
    puts("PASS: actual poll parsing, exact vs rounded usage, invalid/error/missing headers, 429, enterprise, bounded auth retry; no network");
}
