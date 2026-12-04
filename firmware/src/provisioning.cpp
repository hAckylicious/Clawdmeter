// firmware/src/provisioning.cpp
#include "provisioning.h"
#include "wifi_creds.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <lvgl.h>

const char* PROVISION_AP_SSID = "Clawdmeter-Setup";

static WebServer  server(80);
static DNSServer  dns;

static String html_escape(String s) {
    s.replace("&", "&amp;");
    s.replace("<", "&lt;");
    s.replace(">", "&gt;");
    s.replace("\"", "&quot;");
    s.replace("'", "&#39;");
    return s;
}

static String page() {
    String opts;
    WiFi.scanDelete();
    int n = WiFi.scanNetworks();
    Serial.printf("Provisioning: WiFi scan result=%d\n", n);
    for (int i = 0; i < n; i++) {
        String s = WiFi.SSID(i);
        if (!s.length()) continue;
        s = html_escape(s);
        opts += "<option value='" + s + "'>" + s + "</option>";
    }
    WiFi.scanDelete();
    return String("<!doctype html><meta charset=utf-8>"
        "<meta name=viewport content='width=device-width'>"
        "<h2>Clawdmeter WiFi setup</h2>"
        "<p>Select a 2.4 GHz network, or enter its exact name below.</p>"
        "<p><a href='/'>Scan again</a></p>")
        + (opts.length() ? "" : "<p>No networks found, or scan failed. Try scanning again or enter the name manually.</p>")
        + String(
        "<form method=POST action=/save>"
        "<p>Network:<br><select name=ssid><option value=''>Choose a network</option>") + opts + "</select>"
        "<p>Manual network name (overrides selection):<br><input name=manual_ssid maxlength=32 autocapitalize=none spellcheck=false>"
        "<p>Password:<br><input name=pass type=password autocomplete=off>"
        "<p><button type=submit>Save &amp; connect</button></form>";
}

void provisioning_run() {
    WiFi.mode(WIFI_AP_STA);          // STA active so scanNetworks() works
    // A failed WiFi.begin() can leave the station retrying in the background.
    // Stop those attempts before scanning from the fallback setup portal.
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);
    WiFi.softAP(PROVISION_AP_SSID);  // open network
    IPAddress ip = WiFi.softAPIP();
    dns.start(53, "*", ip);          // captive: resolve every host to us

    server.onNotFound([]() {         // captive-portal redirect
        server.sendHeader("Location", "http://" + WiFi.softAPIP().toString());
        server.send(302, "text/plain", "");
    });
    server.on("/", []() { server.send(200, "text/html", page()); });
    server.on("/save", HTTP_POST, []() {
        String ssid = server.arg("ssid");
        String manual_ssid = server.arg("manual_ssid");
        if (manual_ssid.length()) ssid = manual_ssid;
        String pass = server.arg("pass");
        if (ssid.length() && ssid.length() <= 32) {
            wifi_creds_save(ssid, pass);
            server.send(200, "text/html",
                        "<h3>Saved. Rebooting to connect&hellip;</h3>");
            delay(1500);
            ESP.restart();
        } else {
            server.send(400, "text/html", "<h3>Select or enter a valid network name (1-32 bytes).</h3><a href='/'>Back</a>");
        }
    });
    server.begin();
    Serial.printf("Provisioning: join WiFi '%s' then open http://%s\n",
                  PROVISION_AP_SSID, ip.toString().c_str());

    // Pump LVGL each iteration so the setup-screen hint painted by
    // net_init()'s pump_ui() stays live (animations, idle handling) for as
    // long as the captive portal blocks here — it never returns except to
    // reboot after creds are saved.
    for (;;) { dns.processNextRequest(); server.handleClient(); lv_timer_handler(); delay(2); }
}
