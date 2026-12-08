#include "oauth_error.h"
#include "poll_validation.h"
#include <ArduinoJson.h>

bool oauth_refresh_requires_login(int status, const char* body, size_t size) {
    if ((status != 400 && status != 401) || !body || !size || size > 4096) return false;
    JsonDocument error;
    if (deserializeJson(error, body, size)) return false;
    const char* code = nullptr;
    if (error["error"].is<const char*>()) code = error["error"].as<const char*>();
    else if (error["error"]["type"].is<const char*>()) code = error["error"]["type"].as<const char*>();
    else if (error["error"]["code"].is<const char*>()) code = error["error"]["code"].as<const char*>();
    return poll_validation::permanent_refresh_rejection(status, code);
}
