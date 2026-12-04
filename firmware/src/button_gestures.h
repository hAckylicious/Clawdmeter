#pragma once
#include <stdint.h>

// Hardware-independent policy. A chord always wins over a destructive hold.
class ButtonGestures {
public:
    struct Actions {
        bool wake = false;
        bool rotate = false;
        bool power_short = false;
        bool reset_wifi = false;
    };

    Actions update(uint32_t now, bool raw_boot, bool power_held,
                   bool power_down, bool power_short) {
        Actions out;
        if (raw_boot != raw_boot_) {
            raw_boot_ = raw_boot;
            raw_changed_ = now;
            if (raw_boot && !boot_) boot_cancelled_ = false;
        }
        bool was_boot = boot_;
        if (now - raw_changed_ >= DEBOUNCE_MS) boot_ = raw_boot_;
        if (boot_ && !was_boot) {
            boot_started_ = now;
            pending_reset_ = false;
            out.wake = true;
        }

        bool power_activity = power_held || power_down || power_short;
        // Include raw BOOT so a quick chord within the debounce window is safe.
        if ((boot_ || raw_boot) && power_activity) {
            boot_cancelled_ = true;
            suppress_power_ = true;
            pending_reset_ = false;
        }
        // PMU IRQs are polled: allow a late PWR edge to cancel a pending reset.
        if (pending_reset_ && power_activity) {
            pending_reset_ = false;
            boot_cancelled_ = true;
            suppress_power_ = true;
        }
        if (!boot_ && was_boot) {
            if (!boot_cancelled_ && now - boot_started_ >= RESET_HOLD_MS) {
                pending_reset_ = true;
                reset_released_ = now;
            }
        }
        if (power_short) {
            out.rotate = suppress_power_;
            out.power_short = !suppress_power_;
        }
        if (pending_reset_ && !boot_ && !raw_boot &&
            now - reset_released_ >= RELEASE_GUARD_MS) {
            out.reset_wifi = true;
            pending_reset_ = false;
        }
        // Latch suppression across either release order, and while BOOT is held.
        if (!boot_ && !raw_boot && !power_activity) {
            if (!power_idle_) power_idle_since_ = now;
            power_idle_ = true;
            if (now - power_idle_since_ >= RELEASE_GUARD_MS) suppress_power_ = false;
        } else {
            power_idle_ = false;
        }
        return out;
    }

private:
    static constexpr uint32_t DEBOUNCE_MS = 30;
    static constexpr uint32_t RESET_HOLD_MS = 3000;
    static constexpr uint32_t RELEASE_GUARD_MS = 250;
    bool raw_boot_ = false;
    bool boot_ = false;
    bool boot_cancelled_ = false;
    bool suppress_power_ = false;
    bool pending_reset_ = false;
    bool power_idle_ = false;
    uint32_t raw_changed_ = 0;
    uint32_t boot_started_ = 0;
    uint32_t reset_released_ = 0;
    uint32_t power_idle_since_ = 0;
};
