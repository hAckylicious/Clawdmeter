#pragma once
#include "notice.h"
#include "usage_limits.h"
#include <math.h>

namespace notification_policy {
static constexpr uint32_t MIN_SAMPLE_MS = 10000;
static constexpr uint32_t MAX_GAP_MS = 10 * 60 * 1000;

class Window {
public:
    Notice update(LimitWindow sample, bool allowed, int64_t epoch, uint32_t now) {
        if (!seen_ || now - last_ms_ > MAX_GAP_MS || epoch < last_epoch_) {
            baseline(sample, epoch, now);
            return Notice::None;  // no boot/reconnect/clock-correction chimes
        }
        if (now - last_ms_ < MIN_SAMPLE_MS) return Notice::None;
        last_ms_ = now;
        last_epoch_ = epoch;
        if (sample.reset_at != reset_at_) {
            if (candidate_ != sample.reset_at) {
                candidate_ = sample.reset_at;
                candidate_high_ = sample.percent >= 90;
                candidate_full_ = sample.percent >= 100;
                candidate_allowed_ = allowed;
                return Notice::None;
            }
            const bool available = depleted_ && candidate_ > reset_at_ && epoch >= reset_at_ &&
                sample.percent < 90 && candidate_allowed_ && allowed;
            if (depleted_ && candidate_ > reset_at_ && epoch >= reset_at_ &&
                sample.percent < 90 && !available) {
                // A new window observed only on 429 is not proof of usable
                // budget. Retain the episode until two allowed polls confirm.
                candidate_allowed_ = allowed;
                return Notice::None;
            }
            const bool high_at_start = candidate_high_;
            const bool full_at_start = candidate_full_;
            baseline(sample, epoch, now);
            warned_ = high_at_start;
            high_count_ = !warned_ && sample.percent >= 90 ? 1 : 0;
            depleted_ = full_at_start && sample.percent >= 100;
            return available ? Notice::Available : Notice::None;
        }
        candidate_ = 0;
        if (sample.percent >= 100) {
            if (full_count_ < 2) ++full_count_;
            if (full_count_ == 2) depleted_ = true;
        } else full_count_ = 0;
        if (!warned_ && sample.percent >= 90) {
            if (++high_count_ >= 2) { warned_ = true; return Notice::NearFull; }
        } else high_count_ = 0;
        return Notice::None;
    }

private:
    void baseline(LimitWindow s, int64_t epoch, uint32_t now) {
        seen_ = true;
        reset_at_ = s.reset_at;
        last_epoch_ = epoch;
        last_ms_ = now;
        candidate_ = 0;
        warned_ = s.percent >= 90;
        depleted_ = false;
        high_count_ = 0;
        full_count_ = s.percent >= 100 ? 1 : 0;
    }
    bool seen_ = false, warned_ = false, depleted_ = false;
    uint8_t high_count_ = 0, full_count_ = 0;
    uint32_t last_ms_ = 0;
    int64_t last_epoch_ = 0, reset_at_ = 0, candidate_ = 0;
    bool candidate_high_ = false, candidate_full_ = false, candidate_allowed_ = false;
};

class Budget {
public:
    Notice update(const UsageLimits& s, uint32_t now) {
        if (!s.valid || s.observed_at < 1700000000 ||
            !valid(s.session, s.observed_at, 86400) ||
            !valid(s.weekly, s.observed_at, 8 * 86400)) return Notice::None;
        const auto a = session_.update(s.session, s.request_allowed, s.observed_at, now);
        const auto b = weekly_.update(s.weekly, s.request_allowed, s.observed_at, now);
        if (a == Notice::NearFull || b == Notice::NearFull) return Notice::NearFull;
        // Do not announce "available" while another budget still blocks use.
        if ((a == Notice::Available || b == Notice::Available) &&
            s.request_allowed && s.session.percent < 100 && s.weekly.percent < 100) {
            return Notice::Available;
        }
        return Notice::None;
    }
private:
    static bool valid(LimitWindow s, int64_t now, int64_t horizon) {
        return isfinite(s.percent) && s.percent >= 0 && s.percent <= 1000 &&
               s.reset_at > now && s.reset_at - now <= horizon;
    }
    Window session_, weekly_;
};

class Login {
public:
    Notice update(bool permanent_rejection, uint32_t now) {
        if (!permanent_rejection) { pending_ = sent_ = false; return Notice::None; }
        if (!pending_) { pending_ = true; since_ = now; }
        if (!sent_ && now - since_ >= 30000) { sent_ = true; return Notice::Login; }
        return Notice::None;
    }
private:
    bool pending_ = false, sent_ = false;
    uint32_t since_ = 0;
};
}  // namespace notification_policy
