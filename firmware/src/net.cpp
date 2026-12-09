// firmware/src/net.cpp
#include "net.h"
#include "wifi_creds.h"
#include "provisioning.h"
#include "usage_payload.h"
#include "data.h"
#include "ui.h"
#include "usage_rate.h"
#include "splash.h"
#include "settings.h"
#include "night_clock.h"
#include "notifications.h"
#include "claude_oauth.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <lvgl.h>

static WebServer server(80);
static NetState  state = NET_PROVISIONING;
// Leave Arduino's automatic reconnect enabled. This is only a slow fallback:
// reconnect() can disconnect an associated station still waiting for DHCP.
// Calling it every loop can therefore prevent the connection from completing.
static constexpr uint32_t RECONNECT_INTERVAL_MS = 30000;
static uint32_t last_reconnect_ms = 0;

// Pumps LVGL a few times so the panel reflects the latest
// ui_update_net_status() call during the blocking setup/connect stretch in
// net_init(), where loop()'s lv_timer_handler() hasn't started running yet.
static void pump_ui(NetState s) {
    ui_update_net_status(s, IPAddress());
    for (int i = 0; i < 5; i++) { lv_timer_handler(); delay(20); }
}

void apply_usage(const UsageData& d) {
    int g_before = usage_rate_group();
    usage_rate_sample(d.session_pct);
    int g_after = usage_rate_group();
    // Legacy HTTP /usage remains display-only; only main's validated local
    // poll drives alerts. A loose percentage drop is not proof of a refill.
    if (g_after != g_before) {
        Serial.printf("usage rate: group %d -> %d (s=%.2f%%)\n",
            g_before, g_after, d.session_pct);
        if (splash_is_active()) splash_pick_for_current_rate();
    }
    ui_update(&d);
}

static void handle_usage() {
    String body = server.arg("plain");
    UsageData d{};
    if (usage_payload_parse(body.c_str(), body.length(), d)) {
        apply_usage(d);
        server.send(200, "text/plain", "ok");
    } else {
        server.send(400, "text/plain", "bad json");
    }
}

void net_init() {
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
        Serial.printf("WiFi: disconnected, reason=%u\n",
                      (unsigned)info.wifi_sta_disconnected.reason);
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    String ssid, pass;
    if (!wifi_creds_load(ssid, pass)) {
        state = NET_PROVISIONING;
        pump_ui(state);
        provisioning_run();          // never returns (reboots on save)
    }

    state = NET_CONNECTING;
    pump_ui(state);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(ssid.c_str(), pass.c_str());
    Serial.printf("WiFi: connecting to '%s'\n", ssid.c_str());

    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(200);
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi: connect failed, re-provisioning");
        state = NET_PROVISIONING;
        pump_ui(state);
        provisioning_run();          // bad creds -> back to portal
    }

    Serial.printf("WiFi: online, IP=%s\n", WiFi.localIP().toString().c_str());

    // SNTP sync so claude_oauth's expiry math (time(nullptr)) has a real
    // wall clock. Async — claude_oauth guards against an unsynced clock by
    // refreshing proactively until time(nullptr) reports a plausible epoch.
    configTzTime(night_timezone_rule(settings_get().timezone), "pool.ntp.org", "time.nist.gov");

    if (MDNS.begin("clawdmeter")) {
        MDNS.addService("http", "tcp", 80);
        Serial.println("mDNS: clawdmeter.local");
    }

    server.on("/usage", HTTP_POST, handle_usage);
    server.on("/", HTTP_GET, []() {
        String ip = WiFi.localIP().toString();
        if (!claude_oauth_have_login()) {
            String page = String(
                "<html><body>"
                "<h1>Clawdmeter</h1>"
                "<p><a href=\"") + claude_oauth_authorize_url() + "\" target=\"_blank\">Log in to Claude</a></p>"
                "<form method=\"POST\" action=\"/login\">"
                "<p>Paste the code from the Anthropic page:</p>"
                "<input type=\"text\" name=\"code\">"
                "<input type=\"submit\" value=\"Submit\">"
                "</form>"
                "</body></html>";
            server.send(200, "text/html", page);
        } else {
            String page = String(
                "<html><body>"
                "<h1>Clawdmeter</h1>"
                "<p>Logged in &mdash; usage shows on the device.</p>"
                "<p>IP=") + ip + "</p>"
                "<form method=\"POST\" action=\"/logout\">"
                "<input type=\"submit\" value=\"Log out\">"
                "</form>"
                "</body></html>";
            server.send(200, "text/html", page);
        }
    });
    server.on("/login", HTTP_POST, []() {
        String code = server.arg("code");
        bool ok = claude_oauth_exchange(code);
        if (ok) {
            notifications_init();
            server.send(200, "text/plain", "Logged in - return to the device");
        } else {
            server.send(400, "text/plain", "Login failed, try again");
        }
    });
    server.on("/logout", HTTP_POST, []() {
        claude_oauth_logout();
        notifications_init();
        server.send(200, "text/plain", "Logged out");
    });
    server.begin();
    state = claude_oauth_have_login() ? NET_ONLINE_OK : NET_ONLINE_NEEDS_LOGIN;
}

void net_tick() {
    if (state == NET_PROVISIONING) return;
    if (WiFi.status() != WL_CONNECTED) {
        const uint32_t now = millis();
        if (state != NET_CONNECTING) {
            last_reconnect_ms = now;
            Serial.println("WiFi: connection lost; allowing automatic reconnect");
        }
        state = NET_CONNECTING;
        if (now - last_reconnect_ms >= RECONNECT_INTERVAL_MS) {
            // Rate-limit failed calls too; do not turn an immediate failure
            // into another tight retry loop. Unsigned subtraction wraps safely.
            last_reconnect_ms = now;
            const bool started = WiFi.reconnect();
            Serial.printf("WiFi: fallback reconnect %s\n", started ? "requested" : "failed");
        }
        return;
    }
    if (state == NET_CONNECTING) Serial.println("WiFi: connection restored");
    state = claude_oauth_have_login() ? NET_ONLINE_OK : NET_ONLINE_NEEDS_LOGIN;
    server.handleClient();
}

NetState  net_state() { return state; }
IPAddress net_ip()    { return WiFi.localIP(); }
