# Native firmware tests and settings preview

The tests are independent of Arduino and run on a development computer:

```sh
c++ -std=c++17 -UNDEBUG -Wall -Wextra -Werror -fsanitize=undefined \
  firmware/tests/rotation_gestures.cpp -o /tmp/opencode/clawdmeter-rotation-tests
/tmp/opencode/clawdmeter-rotation-tests
```

Alternatively, use `python -m ziglang c++` in place of `c++` if Zig is installed
via the `ziglang` Python package.

**Assertions must stay enabled**, including optimized builds: keep `-UNDEBUG`
(Zig defines `NDEBUG` automatically with optimization). The test entry points
intentionally reject builds with disabled assertions.

Coverage includes standalone BOOT reset on release, release debounce, both
chord-release orders, repeated rotation taps, a long PWR hold, late PMU events,
an entire PWR tap between polls, a chord during BOOT debounce, subsequent normal
button use, `millis()` wraparound, all four display/touch mappings for every
pixel, and two-row rotated flushes at display edges.

Shutdown coverage includes the exact 3s PWR-only threshold, one-shot dispatch,
early release, fresh timing after a new press, suppression of late short IRQs,
BOOT joining just before the deadline or during debounce, full-hold chord
cancellation, recovery after a chord/failed request, unsupported boards, and
timer wraparound. These policy tests do not prove that USB-powered hardware
stays off or that PWR wakes it again; those require an approved device test.

These tests never access hardware or erase credentials.

## Device settings, persistence and idle behavior

```sh
c++ -std=c++17 -UNDEBUG -Wall -Wextra -Werror -fsanitize=undefined \
  -Ifirmware/tests/settings_stubs firmware/tests/settings.cpp \
  firmware/src/settings.cpp firmware/src/brightness.cpp firmware/src/idle.cpp \
  firmware/src/night_clock.cpp \
  -o /tmp/opencode/clawdmeter-settings-tests
/tmp/opencode/clawdmeter-settings-tests
```

Runs the actual settings, brightness and idle implementations against fake
Preferences, time and power/display HALs. Checks versioned encoding, malformed
data, read/write failures, unchanged state on failed saves, existing brightness
levels, reboot reload, original USB-always-on defaults, timed USB display sleep,
Never, consumed wake presses, KEY bounce/chords and timer wraparound. The fake
Preferences API asserts that only the non-secret `clawdmeter` namespace and the
UI keys are touched. No device or stored credentials are used.

The expanded suite also verifies read-only V1→V2 migration (including the
existing 5-minute/USB policy), 64-bit preference validation and save failures,
all nonempty favorite masks and starting animations, guarded last-favorite
removal, pins and night settings after reload, every minute of overnight and
daytime schedules, unsynchronized clocks, equal-time rejection, two-minute
manual-wake wraparound, USB/Never-vs-night precedence, morning wake, four local
timezones, and both Berlin DST transitions. The real clock provider is replaced
with a synthetic epoch; no NTP or other network request is made.

## Headless LVGL menu preview

After building the C6 firmware to populate LVGL dependencies:

```sh
python3 tools/preview_settings.py \
  --build-dir /tmp/opencode/clawdmeter-settings-preview
```

Use `--cc 'python -m ziglang cc' --cxx 'python -m ziglang c++'` if needed.
The helper compiles the real settings UI with host LVGL, fake Preferences and
synthetic HALs. It creates PNG/PPM captures for both display sizes and checks
row bounds, taps, supported/unavailable sound, failed saves, guide navigation,
read-only opening/browsing, actual splash pin/favorite/automatic playback,
independent live previews, night/unsynced-clock pages, and repeated preview
open/close cleanup. The real splash renderer is linked with synthetic heap,
clock and usage-rate providers. No SDL/window server,
firmware main loop, account API or serial connection is involved. A preview
does not validate physical touch mapping, KEY wiring or actual NVS writes.
