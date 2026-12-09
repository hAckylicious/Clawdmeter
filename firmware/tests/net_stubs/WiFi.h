#pragma once
#include <IPAddress.h>
#include <assert.h>
#include <vector>

constexpr int WIFI_STA = 1;
constexpr int WL_IDLE_STATUS = 0;
constexpr int WL_NO_SSID_AVAIL = 1;
constexpr int WL_CONNECTED = 3;
constexpr int WL_CONNECT_FAILED = 4;
constexpr int WL_CONNECTION_LOST = 5;
constexpr int WL_DISCONNECTED = 6;
constexpr int ARDUINO_EVENT_WIFI_STA_DISCONNECTED = 1;
using WiFiEvent_t = int;
struct WiFiEventInfo_t {
    struct { uint8_t reason = 0; } wifi_sta_disconnected;
};

struct FakeWiFi {
    int current_status = WL_CONNECTED;
    int begin_calls = 0;
    int status_calls = 0;
    bool reconnect_result = true;
    std::vector<uint32_t> reconnect_times;
    template <typename Callback> void onEvent(Callback, int) {}
    void mode(int value) { assert(value == WIFI_STA); }
    void setSleep(bool value) { assert(!value); }
    void begin(const char*, const char*) { ++begin_calls; }
    int status() { ++status_calls; return current_status; }
    bool reconnect() {
        reconnect_times.push_back(millis());
        return reconnect_result;
    }
    IPAddress localIP() const { return {}; }
};
inline FakeWiFi WiFi;
