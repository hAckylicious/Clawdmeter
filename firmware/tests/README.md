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

The rotation suite includes full-width 10-line strips at the top/bottom display
edges, matching the internal-RAM draw-buffer plan. `tests/draw_buffers.cpp`
checks even strip height, exact C6 allocation savings and unchanged PSRAM plans;
it also runs through `tools/test_notifications.py` at -O0/-O2 with UBSan.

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
clock and usage-rate providers. RGB565 rendering uses the actual single 10-line
buffer plan and even-area rounding with guard canaries. The helper also runs
the legacy double 20-line RGB565 buffers and compares every capture byte-for-byte
at both display sizes; images must be identical. No SDL/window server,
firmware main loop, account API or serial connection is involved. A preview
does not validate physical touch mapping, KEY wiring or actual NVS writes.

## WiFi reconnect regression

`tests/net.cpp` links the actual `src/net.cpp` with synthetic WiFi, HTTP, mDNS
and clock providers. It runs as part of `tools/test_notifications.py` below,
at -O0/-O2 with UBSan and assertions enabled. No serial port, network socket,
stored credential or real account is accessed.

After losing an established connection, the firmware gives Arduino's existing
automatic reconnect 30 seconds before requesting a fallback `WiFi.reconnect()`.
Fallback calls are limited to one per 30 seconds even when they fail immediately.
The core's automatic retries remain enabled and are not counted as fallback calls.
This matters because the pinned Arduino core's `STAClass::reconnect()` disconnects
an associated station before connecting again: calling it every main-loop tick
can interrupt the period between association and obtaining an IP address.

Coverage includes an hour of simulated stable service, thousands of ticks while
waiting for DHCP, exact retry boundaries, immediate failures, changing offline
statuses, long loop gaps without catch-up bursts, automatic recovery, repeated
brief outages, HTTP/login state restoration and both timer-wrap boundaries.
Credential writes, provisioning, logout and token exchange abort the test.
Boot provisioning behavior, credential storage and OAuth/TLS code are unchanged.
These tests establish the retry throttle, not the cause of the initial WiFi loss
or successful reconnection on physical hardware; a real long-run test is still open.

## Standalone notifications, poll parsing and audio backend

```sh
python3 tools/test_notifications.py \
  --build-dir /tmp/opencode/clawdmeter-notification-tests
```

Use `--cxx 'python -m ziglang c++'` if needed. Requires existing C6 ArduinoJson
headers from a firmware build. Runs -O0 and -O2 with active assertions, strict
warnings and UBSan. No network, actual credentials, NVS, USB device, speaker or
real FreeRTOS scheduler is used.

- Actual alert policy/frontend: 90% confirmation/dedup, silent startup, stale
  gaps/clock rollback, exact exhausted-window refill, 429 vs successful polls,
  another full window, invalid metadata, login delay/wraparound, mute/no backlog.
- Structured OAuth error parser: exact string/type/code forms only, bounded
  size, malformed and misleading errors, transient HTTP failures.
- Actual poll implementation: synthetic HTTPS/OAuth providers, rounded display
  vs raw alert percentages, missing/invalid headers, errors retaining old data,
  429, Enterprise, bounded 401 retry, no request when freshness fails.
- Actual audio engine with I2S/codec/heap/task fakes: TX-only/no microphone,
  main-loop-only codec/amp I2C, chunk bounds, silent driver init, cancellation,
  request expiry, init/heap/task/write failures and codec fault without I2C spam.
- Integer PCM: bounded peak, silent attack/release endpoints, silence notes,
  low DC offset and sub-second patterns at both supported sample rates.

The optional boot jingle is the duration exception: a compact six-second score
streamed through the same worker. Fresh-process scenarios check opt-in, night
mode, unknown clock, unsupported/busy/memory failures and the once-per-process
guard (including account-history resets). Complete worker tests also run the
boot score repeatedly, check immediate cancellation/expiry and verify the PCM;
its generator is checked at both sample rates. This adds no hardware/account
access to the test runner. Host tests cannot establish real startup timing or
acoustic recognition; see the hardware results in `docs/standalone-notifications.md`.

The LVGL preview also checks the Sounds page, three synthetic test buttons,
disabled audio and active-night muting. Manual tone and boot-jingle audibility
have been confirmed on one C6 2.16; calibrated noise/volume, sustained audio+TLS
heap and automatic alert delivery remain unverified. **The legacy HTTPS certificate
verification issue must be fixed before new real-account/device QA.** Do not
force a real limit or revoke an actual login to exercise these tests.
