#pragma once

// Non-secret runtime signal. Only structured invalid_grant during automatic
// refresh sets it; initial setup, manual logout and network failures do not.
bool claude_oauth_login_rejected();
