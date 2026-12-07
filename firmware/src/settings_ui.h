#pragma once

// Local touch menu layered over the current Claude/usage view. Opening it
// neither polls an account nor writes preferences; only setting taps save.
void settings_ui_toggle(void);
void settings_ui_close(void);
bool settings_ui_is_open(void);
void settings_ui_refresh(bool save_ok = true);
void settings_ui_tick(void);
