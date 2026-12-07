#pragma once
#include <stdint.h>

// The dedicated KEY button toggles settings once on a debounced press.
// A hold starting in a BOOT/PWR chord must never open a menu halfway through.
class MenuButton {
public:
    bool update(uint32_t now, bool held, bool blocked) {
        if (held != raw_) {
            raw_ = held;
            changed_ = now;
            if (held) cancelled_ = blocked;
        }
        if (held && blocked) cancelled_ = true;
        if (now - changed_ < 30 || stable_ == raw_) return false;
        stable_ = raw_;
        return stable_ && !cancelled_;
    }

private:
    bool raw_ = false;
    bool stable_ = false;
    bool cancelled_ = false;
    uint32_t changed_ = 0;
};
