#ifdef NDEBUG
#error "Native tests require -UNDEBUG."
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <WiFi.h>
#include <WebServer.h>
#include "../src/net.h"
#include "../src/settings.h"

uint32_t fake_ms = 0;
static bool have_login = true;
static int credential_reads = 0;
static int login_reads = 0;

bool wifi_creds_load(String& ssid, String& pass) {
    ++credential_reads;
    ssid = "synthetic-network";
    pass = "synthetic-fixture";
    return true;
}
// Any write, logout, token exchange or provisioning is a test failure.
void wifi_creds_save(const String&, const String&) { abort(); }
void wifi_creds_clear() { abort(); }
void provisioning_run() { abort(); }
bool claude_oauth_have_login() { ++login_reads; return have_login; }
String claude_oauth_authorize_url() { abort(); }
bool claude_oauth_exchange(const String&) { abort(); }
void claude_oauth_logout() { abort(); }
void notifications_init() { abort(); }
const DeviceSettings& settings_get() { static DeviceSettings settings; return settings; }
const char* night_timezone_rule(uint8_t) { return "UTC0"; }
void ui_update_net_status(NetState, IPAddress) {}
void ui_update(const UsageData*) { abort(); }
bool usage_payload_parse(const char*, size_t, UsageData&) { abort(); }
bool usage_rate_sample(float) { abort(); }
int usage_rate_group() { abort(); }
bool splash_is_active() { abort(); }
void splash_pick_for_current_rate() { abort(); }

static void tick(uint32_t now, int status) {
    fake_ms = now;
    WiFi.current_status = status;
    const int clients_before = fake_http_clients;
    const int login_before = login_reads;
    const int status_before = WiFi.status_calls;
    net_tick();
    // No blocking delay, credentials reload or second status sampling.
    assert(fake_ms == now);
    assert(credential_reads == 1 && WiFi.begin_calls == 1);
    assert(WiFi.status_calls == status_before + 1);
    if (status == WL_CONNECTED) {
        assert(net_state() == (have_login ? NET_ONLINE_OK : NET_ONLINE_NEEDS_LOGIN));
        assert(fake_http_clients == clients_before + 1);
        assert(login_reads == login_before + 1);
    } else {
        assert(net_state() == NET_CONNECTING);
        assert(fake_http_clients == clients_before && login_reads == login_before);
    }
}

int main() {
    // Provisioning state is inert; successful startup uses synthetic creds only.
    net_tick();
    assert(WiFi.status_calls == 0 && WiFi.reconnect_times.empty());
    net_init();
    assert(net_state() == NET_ONLINE_OK);
    assert(credential_reads == 1 && WiFi.begin_calls == 1);

    // Stable service for an hour must never request a reconnect.
    for (uint32_t t = 1000; t <= 3600000; t += 1000) tick(t, WL_CONNECTED);
    assert(WiFi.reconnect_times.empty());

    // Regression: an associated station awaiting DHCP is not fully online.
    // Give the automatic recovery 30s, even with thousands of loop iterations.
    const uint32_t lost = 3600001;
    for (uint32_t dt = 0; dt < 30000; ++dt) tick(lost + dt, WL_IDLE_STATUS);
    assert(WiFi.reconnect_times.empty());
    tick(lost + 30000, WL_IDLE_STATUS);
    assert(WiFi.reconnect_times.size() == 1 && WiFi.reconnect_times.back() == lost + 30000);
    for (int i = 0; i < 10000; ++i) tick(lost + 30000, WL_IDLE_STATUS);
    assert(WiFi.reconnect_times.size() == 1);

    // Immediate failure is also throttled. Different failure statuses must not
    // reset the deadline, nor does a long main-loop gap cause catch-up retries.
    WiFi.reconnect_result = false;
    tick(lost + 59999, WL_NO_SSID_AVAIL);
    assert(WiFi.reconnect_times.size() == 1);
    tick(lost + 60000, WL_CONNECT_FAILED);
    assert(WiFi.reconnect_times.size() == 2);
    tick(lost + 60001, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 2);
    tick(lost + 200000, WL_CONNECTION_LOST);
    assert(WiFi.reconnect_times.size() == 3);
    tick(lost + 200001, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 3);

    // Natural recovery cancels the old deadline and resumes HTTP/login state.
    tick(lost + 200002, WL_CONNECTED);
    have_login = false;
    tick(lost + 200003, WL_CONNECTED);
    const uint32_t again = lost + 200004;
    tick(again, WL_DISCONNECTED);
    tick(again + 29999, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 3);
    tick(again + 30000, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 4);

    // A brief automatic recovery needs no fallback, even on repeated outages.
    for (uint32_t i = 0; i < 100; ++i) {
        const uint32_t t = again + 40000 + i * 10000;
        tick(t, WL_CONNECTED);
        tick(t + 1, WL_DISCONNECTED);
        tick(t + 5000, WL_CONNECTED);
    }
    assert(WiFi.reconnect_times.size() == 4);

    // millis() wraps after ~49 days, both during the initial grace period and
    // between retries. These remain exact 30s boundaries, never a retry storm.
    const uint32_t wrap = UINT32_MAX - 10000;
    tick(wrap - 1, WL_CONNECTED);
    tick(wrap, WL_DISCONNECTED);
    tick(wrap + 29999, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 4);
    tick(wrap + 30000, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 5);
    tick(wrap + 59999, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 5);
    tick(wrap + 60000, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 6);
    tick(wrap + 60001, WL_CONNECTED);

    const uint32_t before_wrap = UINT32_MAX - 40000;
    tick(before_wrap - 1, WL_CONNECTED);
    tick(before_wrap, WL_DISCONNECTED);
    tick(before_wrap + 30000, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 7);
    tick(before_wrap + 59999, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 7);
    tick(before_wrap + 60000, WL_DISCONNECTED);
    assert(WiFi.reconnect_times.size() == 8);
    tick(before_wrap + 60001, WL_CONNECTED);

    puts("net: reconnect throttle, DHCP grace, failures, recovery, HTTP/login, wraparound passed");
}
