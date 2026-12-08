#pragma once
#include <stddef.h>

// Parses only a bounded, structured error code; never prints/stores the body.
bool oauth_refresh_requires_login(int http_status, const char* body, size_t size);
