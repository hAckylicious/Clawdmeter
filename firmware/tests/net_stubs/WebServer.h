#pragma once
#include <Arduino.h>
#include <assert.h>

constexpr int HTTP_GET = 0;
constexpr int HTTP_POST = 1;
inline int fake_http_clients = 0;
struct WebServer {
    explicit WebServer(int port) { assert(port == 80); }
    template <typename Callback> void on(const char*, int, Callback) {}
    String arg(const char*) { return ""; }
    void send(int, const char*, const String&) {}
    void begin() {}
    void handleClient() { ++fake_http_clients; }
};
