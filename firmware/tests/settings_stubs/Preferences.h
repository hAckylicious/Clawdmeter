#pragma once
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace fake_preferences {
inline bool can_read = true;
inline bool can_write = true;
inline bool fail_write = false;
inline uint32_t ui_cfg = 0;
inline uint64_t ui_cfg2 = 0;
inline uint8_t brt_idx = 0xFF;
inline int writes = 0;
}

class Preferences {
public:
    bool begin(const char* name, bool read_only) {
        assert(strcmp(name, "clawdmeter") == 0);  // no account/WiFi access
        read_only_ = read_only;
        open_ = read_only ? fake_preferences::can_read : fake_preferences::can_write;
        return open_;
    }
    void end() { open_ = false; }
    uint32_t getUInt(const char* key, uint32_t) {
        assert(open_ && strcmp(key, "ui_cfg") == 0);
        return fake_preferences::ui_cfg;
    }
    uint8_t getUChar(const char* key, uint8_t) {
        assert(open_ && strcmp(key, "brt_idx") == 0);
        return fake_preferences::brt_idx;
    }
    uint64_t getULong64(const char* key, uint64_t) {
        assert(open_ && strcmp(key, "ui_cfg2") == 0);
        return fake_preferences::ui_cfg2;
    }
    size_t putULong64(const char* key, uint64_t value) {
        assert(open_ && !read_only_ && strcmp(key, "ui_cfg2") == 0);
        ++fake_preferences::writes;
        if (fake_preferences::fail_write) return 0;
        fake_preferences::ui_cfg2 = value;
        return sizeof(value);
    }
    size_t putUInt(const char* key, uint32_t value) {
        assert(open_ && !read_only_ && strcmp(key, "ui_cfg") == 0);
        ++fake_preferences::writes;
        if (fake_preferences::fail_write) return 0;
        fake_preferences::ui_cfg = value;
        return sizeof(value);
    }
    size_t putUChar(const char* key, uint8_t value) {
        assert(open_ && !read_only_ && strcmp(key, "brt_idx") == 0);
        ++fake_preferences::writes;
        if (fake_preferences::fail_write) return 0;
        fake_preferences::brt_idx = value;
        return sizeof(value);
    }
private:
    bool open_ = false;
    bool read_only_ = true;
};
