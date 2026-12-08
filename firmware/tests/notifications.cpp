#ifdef NDEBUG
#error "Native tests require -UNDEBUG."
#endif
#include "../src/notification_policy.h"
#include "../src/poll_validation.h"
#include "../src/oauth_error.h"
#include "../src/notice_pcm.h"
#include "../src/notifications.h"
#include "../src/settings.h"
#include "../src/night_clock.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <initializer_list>
#include <limits>

uint32_t fake_ms = 0;
static DeviceSettings config;
static bool quiet = false, audio = true, accept_audio = true, rejected = false;
static bool synced = true;
static int played = 0, stopped = 0;
static Notice last_notice = Notice::None;
static SoundRequestResult request_result = SoundRequestResult::Queued;
const DeviceSettings& settings_get() { return config; }
NightClock night_clock_now() { return {synced, 0, quiet}; }
bool claude_oauth_login_rejected() { return rejected; }
bool sound_hal_available() { return audio; }
bool sound_hal_play_notice(Notice kind) {
    if (!accept_audio) return false;
    ++played; last_notice = kind; return true;
}
void sound_hal_stop() { ++stopped; }
SoundRequestResult sound_hal_request_notice(Notice kind) {
    if (request_result != SoundRequestResult::Queued) return request_result;
    return sound_hal_play_notice(kind) ? SoundRequestResult::Queued : SoundRequestResult::Busy;
}

static UsageLimits sample(float session, float weekly, int64_t epoch = 1700003500) {
    return {true, true, epoch, {session, 1700003600}, {weekly, 1700604800}};
}

static void budget_policy() {
    notification_policy::Window w;
    assert(w.update({20, 10000}, true, 100, 0) == Notice::None);
    assert(w.update({90, 10000}, true, 160, 60000) == Notice::None);
    assert(w.update({90, 10000}, true, 160, 60001) == Notice::None);  // duplicate
    assert(w.update({89.99f, 10000}, true, 220, 120000) == Notice::None);
    assert(w.update({90, 10000}, true, 280, 180000) == Notice::None);
    assert(w.update({95, 10000}, true, 340, 240000) == Notice::NearFull);
    for (int i = 5; i < 30; ++i) {
        assert(w.update({i % 2 ? 85.0f : 99.0f, 10000}, true, 100 + i * 60, i * 60000) == Notice::None);
    }
    notification_policy::Budget startup;
    auto s = sample(100, 10);
    assert(startup.update(s, 0) == Notice::None);  // startup is always silent
    s.observed_at += 60;
    assert(startup.update(s, 60000) == Notice::None);  // confirms exhaustion
    s.observed_at = 1700003601; s.session = {0, 1700007200};
    assert(startup.update(s, 101000) == Notice::None);  // first new-window sample
    s.observed_at += 60;
    assert(startup.update(s, 161000) == Notice::Available);
    s.observed_at += 60;
    assert(startup.update(s, 221000) == Notice::None);

    notification_policy::Budget rate_limited;
    s = sample(100, 10); rate_limited.update(s, 0);
    s.observed_at += 60; rate_limited.update(s, 60000);
    s.observed_at = 1700003601; s.session = {0, 1700007200}; s.request_allowed = false;
    assert(rate_limited.update(s, 101000) == Notice::None);
    s.observed_at += 60;
    assert(rate_limited.update(s, 161000) == Notice::None);
    s.request_allowed = true; s.observed_at += 60;
    assert(rate_limited.update(s, 221000) == Notice::None);
    s.observed_at += 60;
    assert(rate_limited.update(s, 281000) == Notice::Available);

    for (bool allowed : {false, true}) {
        notification_policy::Budget b;
        auto a = sample(100, 100);
        assert(b.update(a, 0) == Notice::None);
        a.observed_at += 60; assert(b.update(a, 60000) == Notice::None);
        a.observed_at = 1700003601; a.session = {0, 1700007200};
        a.request_allowed = allowed;
        assert(b.update(a, 101000) == Notice::None);
        a.observed_at += 60;
        assert(b.update(a, 161000) == Notice::None);  // weekly still full, or 429
    }
    notification_policy::Budget no_limit;
    s = sample(95, 10); no_limit.update(s, 0);
    s.observed_at += 60; no_limit.update(s, 60000);
    s.observed_at = 1700003601; s.session = {0, 1700007200};
    no_limit.update(s, 101000);
    s.observed_at += 60;
    assert(no_limit.update(s, 161000) == Notice::None);  // 95% was not exhaustion

    notification_policy::Budget invalid;
    for (float bad : {-1.0f, std::numeric_limits<float>::infinity(),
                      std::numeric_limits<float>::quiet_NaN(), 1001.0f}) {
        s = sample(bad, 10);
        assert(invalid.update(s, 0) == Notice::None);
    }
    s = sample(0, 10); s.session.reset_at = 0;
    assert(invalid.update(s, 0) == Notice::None);
    s = sample(100, 10); invalid.update(s, 0);
    s.observed_at += 60; invalid.update(s, 60000);
    s.observed_at = 1700003601; s.session = {0, 1700007200};
    assert(invalid.update(s, 800000) == Notice::None);  // stale reconnect rebaseline

    notification_policy::Window wrap;
    const uint32_t start = UINT32_MAX - 30000;
    wrap.update({0, 10000}, true, 100, start);
    wrap.update({90, 10000}, true, 160, start + 60000U);
    assert(wrap.update({90, 10000}, true, 220, start + 120000U) == Notice::NearFull);
    assert(wrap.update({100, 10000}, true, 50, start + 180000U) == Notice::None);  // clock rollback
}

static void parsing() {
    float value = -1;
    assert(poll_validation::fraction("0.899", value) && value < 90);
    assert(poll_validation::fraction("0.9", value) && value == 90);
    assert(poll_validation::fraction("1", value) && value == 100);
    for (const char* bad : {"", "junk", "nan", "inf", "-0.1", "0.9junk", "99", "1e99"}) {
        assert(!poll_validation::fraction(bad, value));
    }
    int64_t epoch = 0;
    assert(poll_validation::reset_epoch("1796684400", epoch) && epoch == 1796684400);
    for (const char* bad : {"", "0", "-1", "1700000000x", "999999999999999999999999"}) {
        assert(!poll_validation::reset_epoch(bad, epoch));
    }
    for (int status : {-1, 0, 301, 400, 401, 403, 500, 503}) assert(!poll_validation::usable_status(status));
    for (int status : {200, 201, 204, 299, 429}) assert(poll_validation::usable_status(status));
    for (const char* body : {"{\"error\":\"invalid_grant\"}",
         "{\"error\":{\"type\":\"invalid_grant\"}}", "{\"error\":{\"code\":\"invalid_grant\"}}"}) {
        assert(oauth_refresh_requires_login(400, body, strlen(body)));
        assert(oauth_refresh_requires_login(401, body, strlen(body)));
        for (int code : {-1, 200, 403, 429, 500}) assert(!oauth_refresh_requires_login(code, body, strlen(body)));
    }
    for (const char* body : {"invalid_grant", "{}", "{broken", "{\"error\":\"invalid_grant_extra\"}",
         "{\"error\":{\"message\":\"invalid_grant\"}}", "{\"error\":\"server_error\"}"}) {
        assert(!oauth_refresh_requires_login(400, body, strlen(body)));
    }
    assert(!oauth_refresh_requires_login(400, "{}", 4097));
}

static void frontend() {
    notifications_init(); played = 0;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Disabled);
    config.sound = true; quiet = true;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Quiet);
    quiet = false; config.night_enabled = true; synced = false;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Quiet);
    config.night_enabled = false; synced = true; audio = false;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Unavailable);
    audio = true; accept_audio = false;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Busy);
    accept_audio = true;
    request_result = SoundRequestResult::LowMemory;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::LowMemory);
    assert(strcmp(notifications_test_message(SoundTestResult::LowMemory),
                  "Not enough free memory for audio.") == 0);
    request_result = SoundRequestResult::Invalid;
    assert(notifications_test(Notice::None) == SoundTestResult::Invalid);
    request_result = SoundRequestResult::Unavailable;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Unavailable);
    assert(played == 0);
    request_result = SoundRequestResult::Queued;
    assert(notifications_test(Notice::NearFull) == SoundTestResult::Queued);
    assert(played == 1 && last_notice == Notice::NearFull);
    notifications_init(); played = 0;
    auto s = sample(10, 10, 1700000000);
    fake_ms = 0; notifications_on_usage(s);
    fake_ms += 60000; s.observed_at += 60; s.session.percent = 90; notifications_on_usage(s);
    config.sound = false;
    fake_ms += 60000; s.observed_at += 60; notifications_on_usage(s);
    config.sound = true;
    notifications_tick();
    fake_ms += 60000; s.observed_at += 60; notifications_on_usage(s);
    assert(played == 0);  // muted event consumed, never replayed after enable

    notifications_init(); played = 0; rejected = true; quiet = true;
    fake_ms = UINT32_MAX - 1000; notifications_tick();
    fake_ms += 29999; notifications_tick();
    assert(played == 0);
    fake_ms += 1; notifications_tick();  // consumes login alert while quiet
    quiet = false; fake_ms += 60000; notifications_tick();
    assert(played == 0);
    rejected = false; notifications_tick();
    rejected = true; notifications_tick();
    fake_ms += 30000; notifications_tick();
    assert(played == 1 && last_notice == Notice::Login);
    fake_ms += 300000; notifications_tick();
    assert(played == 1);
    const auto before = stopped;
    config.sound = false; notifications_tick();
    assert(stopped > before);  // immediate cancellation when mute/night starts
}

static void boot_case(const char* scenario) {
    notifications_init(); played = 0;
    config.sound = true;
    if (strcmp(scenario, "boot-muted") == 0) config.sound = false;
    if (strcmp(scenario, "boot-night") == 0) quiet = true;
    if (strcmp(scenario, "boot-unsynced") == 0) { config.night_enabled = true; synced = false; }
    if (strcmp(scenario, "boot-unknown-day") == 0) synced = false;
    if (strcmp(scenario, "boot-unavailable") == 0) audio = false;
    if (strcmp(scenario, "boot-busy") == 0) accept_audio = false;
    if (strcmp(scenario, "boot-memory") == 0) request_result = SoundRequestResult::LowMemory;
    const bool allowed = strcmp(scenario, "boot-enabled") == 0 || strcmp(scenario, "boot-unknown-day") == 0;
    notifications_boot_once();
    assert(played == int(allowed));
    if (allowed) assert(last_notice == Notice::Boot);
    else assert(last_notice == Notice::None);
    // Unmute, synchronize, recover the driver and simulate an account change.
    // A suppressed/completed boot jingle must never be retried later.
    config.sound = true; quiet = false; synced = true; audio = true; accept_audio = true;
    request_result = SoundRequestResult::Queued;
    for (int i = 0; i < 100; ++i) notifications_boot_once();
    notifications_init();
    notifications_boot_once();
    assert(played == int(allowed));
    puts("PASS: once-per-boot jingle, opt-in/night/unknown-clock/busy/availability/memory gate, no late replay or account-change replay");
}

static void tones() {
    for (uint32_t rate : {11025U, 44100U}) {
        for (auto kind : {Notice::NearFull, Notice::Available, Notice::Login, Notice::Boot}) {
            uint32_t total = 0;
            for (uint8_t i = 0; i < notice_pcm::count(kind); ++i) {
                const auto note = notice_pcm::note(kind, i);
                notice_pcm::Tone tone(note, rate);
                assert(tone.frames() == rate * note.ms / 1000);
                int64_t sum = 0;
                int peak = 0;
                for (uint32_t n = 0; n < tone.frames(); ++n) {
                    const int v = tone.next();
                    assert(v >= -4500 && v <= 4500);
                    if (!n || n + 1 == tone.frames()) assert(v == 0);
                    if (!note.hz) assert(v == 0);
                    if (abs(v) > peak) peak = abs(v);
                    sum += v;
                }
                assert(!note.hz || peak > 3000);
                assert(llabs(sum) / tone.frames() < 100);
                assert(tone.next() == 0);
                total += tone.frames();
            }
            if (kind == Notice::Boot) {
                // Per-segment sample rounding loses at most one frame each.
                assert(total <= rate * 6 && total + notice_pcm::count(kind) >= rate * 6);
                assert(notice_pcm::count(kind) == 34);
                assert(notice_pcm::note(kind, 0).hz == 880);
                assert(notice_pcm::note(kind, notice_pcm::count(kind)).ms == 0);
            } else assert(total < rate);  // ordinary notifications stay sub-second
        }
    }
}

int main(int argc, char** argv) {
    if (argc == 2 && strncmp(argv[1], "boot-", 5) == 0) {
        boot_case(argv[1]); return 0;
    }
    assert(argc == 1);
    budget_policy(); parsing(); frontend(); tones();
    puts("PASS: budget edges/dedup/refill, strict headers/OAuth errors, login delay, mute/no-backlog, bounded integer PCM");
}
