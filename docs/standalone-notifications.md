# Standalone sound notifications

## Current verified status

On 2026-12-08, all three manual test tones and the six-second instrumental boot
jingle were confirmed audible on a C6 2.16. The final Login triple-beep pattern
was also explicitly approved as distinct from Near full. The final app was
app-only flashed and fully read-back verified; boot region, table sector and
OTA metadata were unchanged. No private backups, serial logs, flash helpers,
local credentials or build artifacts belong in the repository.

The implementation uses the worker-only 5-KiB memory gate and single 10-line
internal-RAM display strip described below. All 46 native scenario runs, four
firmware builds and headless LVGL regressions pass. Automatic real-world alert
delivery, extended operation and concurrent audio/HTTPS stress testing remain
unverified. Legacy HTTPS certificate verification is still unresolved.

The investigation notes below record earlier intermediate builds and their
limitations; they are not the current feature status.

## Initial memory investigation (history)

The initial audio app was flashed and read-back verified on Anni's C6 2.16 on
2026-12-08. Anni enabled sounds, but every manual test reported "Audio busy;
try again." and no tone was heard. A
diagnostic update distinguishes low memory from a busy player;
it does not reduce the existing memory reserve or fix the underlying cause.
That update was subsequently app-only flashed and completely read-back verified
on the same board with explicit approval; boot region, table sector and OTA
metadata were unchanged. Anni then confirmed "Not enough free memory for
audio": the 100-KiB largest-internal-block admission guard blocks playback.
The exact available block size was not measured. A subsequent update reclaims
display-buffer RAM without lowering the guard. That 2,092,864-byte app was
app-only flashed and fully read-back verified on the same C6 with fresh approval;
boot region, table sector and OTA metadata were unchanged. Anni reports that
manual tests still show "not enough memory" after this update. The unchanged
admission guard still blocks audio; exact block sizes and acoustic operation
remain unmeasured. This does not establish that the hardware cannot play audio.
No hooks,
desktop application, session events or extra account requests are introduced.
These are usage/login signals, **not** "Claude is finished/waiting for approval".

## Boot jingle (flashed and acoustically confirmed)

At Anni's request, normal startup can play a roughly six-second instrumental
two-phrase boot jingle. Its compact score is transposed to 880–1,480 Hz, with
short articulation gaps; the source reference is linked next to the score.
There is no recording, lyrics, whole-song asset, whole-clip PCM allocation or
additional DMA/task stack. The existing streaming player is reused. Existing
Near full, Available and Login patterns, volume and 5-KiB admission stay intact.

The first normal loop, after WiFi/setup returns and the splash is ready,
attempts it once through the same opt-in/night/availability/memory gates.
Sound Off, active night mode or enabled-but-unsynchronized night mode suppress
it. Busy, unsupported, memory-rejected or expired requests are consumed rather
than replayed later. The once-per-process guard survives account-history resets;
login/logout, reconnect, later clock synchronization or enabling sound cannot
trigger another boot jingle. A real reboot resets that guard. First-time captive
portal setup does not reach the normal loop until setup is completed/rebooted,
so no jingle is promised during the provisioning portal. Mute/night/shutdown can
cancel a playing jingle through the existing stop path. There are no added
network/account requests, credential or preference writes, or boot delay.

Host QA: 46 native scenario runs at -O0/-O2 with UBSan and active assertions;
boot opt-in/night/unknown-time/availability/busy/memory cases and lifetime guard;
long-jingle cancellation/expiry; complete repeated worker/PCM checks including
tone frequencies, silent gaps, stereo, peak bounds and DMA-drain silence. The
generator is checked at both 11,025 and 44,100 Hz. All four firmware builds and
the real RGB565 LVGL menu/splash regression previews pass. With fresh approval,
the 2,094,016-byte app was subsequently
app-only flashed on the same C6 and fully read-back verified; boot region,
partition-table sector and OTA metadata remained unchanged. The bounded
15-second liveness check received the expected firmware response without
observed crash markers, but captured no boot lifecycle lines. Neither playback
nor a suppression reason can be inferred from that absence. Anni subsequently
confirmed that the startup jingle worked perfectly. Detailed startup latency,
extended operation and concurrent HTTPS stress behavior remain unmeasured.

## Login-only investigation (history)

Anni confirms **Available and Near full are audible** on the flashed 5-KiB-gate
app. The Login test remains silent while the footer says "Test sound requested".
This establishes queue admission only, not actual worker startup or completion.
The cause on hardware is still unknown; no tone pitches or volume were changed.

New host tests run every complete notice three times through the actual worker
and fake I2S, for both codec-mute and amplifier-hook lifecycles. They verify
stereo equality, exact duration, peak bounds, tone frequency by positive zero
crossings, Login's 440/440/330-Hz segments and silent gaps, and the DMA-drain
silence. All 26 native scenario runs at -O0/-O2 with active assertions/UBSan and
all four PlatformIO builds pass. The Login PCM is not silent in these tests.

The diagnostic update logs queue admission, task creation/failure,
request expiry, startup memory rejection, output-enable failure, cancellation
and completion. Completion includes successful full-write bytes and generated
PCM peak, not proof of acoustic output. Only the main loop logs or touches
codec/amp I2C; the worker publishes two bounded counters before its existing
atomic completion release. There is no extra render buffer or heap allocation.
This 2,093,760-byte app was subsequently app-only flashed with fresh approval
and completely read-back verified on the same C6; boot region, table sector and
OTA metadata were unchanged. The approved 60-second passive capture recorded
seven Login requests with task creation and completion: each reported 27,308
successful full-write bytes, PCM peak 4,500, no cancellation and no write error.
Available (22,016 bytes) and Near full (16,724 bytes) also completed at peak
4,500. Largest internal block at each queue admission was 83,956 bytes. No crash
markers were observed in that bounded capture, and no serial command/reset or
network configuration change was requested. This establishes successful API
submission/completion, not physical I2S/DAC output or audibility. Anni confirmed
the original Login pattern was still inaudible in this run. The lower frequencies
could be relevant to the speaker/codec path, but that is not a confirmed cause.

### Higher-pitch update (audible on hardware)

Anni confirms Login remained inaudible during that diagnostic capture while
the other tests were audible. The next local candidate changes only Login's
440/440/330-Hz pitches to 720/720/540 Hz, reusing the pitches confirmed audible
in Near full. Durations, silent gaps, amplitude, codec volume, memory admission,
worker lifecycle, logging and HTTPS behavior are unchanged. This is a targeted
audibility experiment, not an established root-cause fix. The backend tests
independently pin those Login frequencies and the unchanged 120/50/120/50/140-ms
rhythm, then check the complete submitted PCM and lifecycle. All 26 native
scenario runs at -O0/-O2 and all four firmware builds pass. With fresh approval,
the higher-pitch app was then app-only flashed and completely read-back verified
on the same C6; boot region, table sector and OTA metadata were unchanged. The
bounded liveness check received the expected response without observed crash
markers, and Anni subsequently confirmed the higher Login tone is audible.
She requested a more distinct pattern compared with Near full. The app has the same
byte length as its diagnostic predecessor but different contents; size is not
identity.

### Distinct Login rhythm (flashed and approved)

Only Login is changed again: three equal 720-Hz notes of 100 ms each, separated
by two 100-ms silent gaps. Near full remains two adjacent falling notes and
Available remains three adjacent rising notes. Volume, amplitude, memory gate,
codec setup, worker lifecycle, logging and HTTPS are unchanged. Native complete
worker/PCM tests independently pin the new Login pitches/durations and unchanged
other pitches, and verify frequency, gaps, stereo, peak, drain and repeatability.
All 26 native scenario runs and all four firmware builds pass. With fresh
approval, this app was then app-only flashed and completely read-back verified
on the same C6; boot region, table sector and OTA metadata remained unchanged.
The bounded liveness check passed without observed crash markers. Anni then
explicitly approved the sound and its distinction from Near full. Automatic
alert delivery, long-term operation and simultaneous HTTPS load remain outside
that acoustic confirmation.

## Audio-only memory admission

Anni explicitly requested removal of the additional 96-KiB TLS heap reserve
after both flashed versions still rejected audio. The latest update
therefore gates only on 5 KiB: the existing 4-KiB worker stack plus a 1-KiB
TCB/allocator margin. Both request admission and queued startup use that limit;
the real FreeRTOS allocation failure still cancels/mutes without retrying or
accumulating a backlog. This is not a guarantee of TLS/UI headroom, and the
margin is not an exact measurement of task allocator cost. Existing HTTPS
configuration and certificate-verification behavior are untouched. The smaller
single display strip is retained.

Native tests cover rejection at 5 KiB minus one byte, admission at exactly
5 KiB, and actual worker startup at 64 KiB (previously rejected by the TLS
reserve), plus pending/playing, cancellation and heap/task/codec/write failures.
All 22 native scenario runs at -O0/-O2 with UBSan/active assertions and all four
PlatformIO builds pass. This 2,092,880-byte app has now been app-only flashed
with fresh approval and completely read-back verified on the same C6. Boot
region, partition-table sector and OTA metadata were unchanged. A bounded
serial liveness check received the expected firmware response without crash
markers, but did not establish audio operation. The subsequent acoustic tests
are documented above; simultaneous audio/HTTPS stress behavior remains open.

## Three events

- **Near full:** crossing 90% in either the 5-hour or weekly Pro/Max window,
  confirmed by two valid observations at least 10 seconds apart. Each observed
  window warns once, even if usage moves below/above 90% again. Raw percentages
  drive this, not rounded UI labels. The initial sample is a silent baseline.
- **Available:** the device previously observed at least 100% twice, then
  observes a later reset window after the old reset time and utilization below
  90%. Two successful (2xx) polls must confirm it; a 429 is not proof of usable
  budget. Another full window suppresses the "available" sound. A mere 5%
  utilization drop, an empty header or a server error is not a refill.
- **Login:** an exact structured `invalid_grant` response on HTTP 400/401 during
  automatic OAuth refresh, still unresolved 30 seconds later. Initial setup,
  explicit logout, DNS/TLS/WiFi failures, HTTP 5xx/429, malformed JSON, and an
  `invalid_grant` substring in an error message do not produce it. The signal is
  runtime-only; it does not survive a reboot into the initial login screen.

Only validated, complete on-device Pro/Max poll metadata feeds this policy.
Enterprise data still displays without these window notifications. The legacy
LAN `POST /usage` endpoint is display-only and cannot trigger sounds. Polls
with missing/bad utilization or HTTP errors retain the previous display instead
of inventing 0%; missing reset epochs disable sounds for that sample. HTTP
failures/bad headers use the ordinary 60-second interval, not faster retries.
Transport failures retain the existing 10-second retry behavior. The existing
single refresh-and-retry on 401 remains bounded.

## Quiet behavior

Sounds default to **off** and use the existing saved `sound` preference. The
**Sounds** menu offers Enabled and three explicit test buttons. Tests do not
query an account, simulate usage or modify credentials. Tests, `buzz`, and
automatic sounds all honor the same mute/night/availability gate.

Muted/night-time/busy events are consumed, not queued for a later burst.
Gaps over 10 minutes and backward clock corrections establish a silent new
baseline. Deduplication is in RAM; no flash writes are made for each sample or
notification. Account login/logout resets alert history. Ordinary display
sleep does **not** mute; scheduled night mode does, including during its manual
wake interval. Turning sound off, entering night mode or starting PMU shutdown
cancels pending/active playback.
If night mode is enabled but its clock is not yet valid, sounds also stay muted
until time is known; the display's separate fail-open night policy is unchanged.

## Audio implementation

- C6 2.16 uses its previously verified ES8311/I2S output pins (MCLK 19,
  BCLK 20, WS 22, DOUT 23, address 0x18), at 11025 Hz and initial codec volume
  60. There is no MCU amplifier-enable pin; the DAC is muted between tones.
- S3 ports keep their board-specific amplifier hooks and 44100 Hz setup. The
  C6 1.8 remains unsupported until its amplifier path is independently checked.
- Short falling/rising/repeated tone patterns use bounded integer DDS synthesis
  (peak 4500/32767 with attack/release ramps). No floating-point render, full
  PCM allocation or microphone/RX DMA is used. Driver initialization itself is
  silent; only the separate normal-startup hook can request the boot jingle.
- One 4-KiB worker writes chunks of at most 768 bytes and drains TX with silence.
  All codec/amp I2C stays on the main loop, never the playback task. Atomic
  completion/cancellation protects lifecycle; only one pending/current sound
  is accepted, without a playlist or automatic retry. A queued request older
  than one second is discarded after a blocking main-loop operation.
- The latest flashed app uses only a 5-KiB largest-internal-block worker admission
  check (see above); its predecessor used the old 100-KiB check.
  Init/task/write/codec failures leave audio inert or cancel the request; a
  failed codec operation is not retried on every UI tick. This guard is not a
  substitute for real C6 audio+TLS heap/latency and acoustic testing.

Manual admission results distinguish queued, unavailable, busy, low memory and
invalid sound requests. Low memory means the largest internal 8-bit block is
below the worker admission threshold; it is not an active sound.
The existing boolean playback API remains a compatibility wrapper. "Test sound
requested" only acknowledges queue admission, not worker startup or audibility.
Host tests cover the boundary at 5 KiB and one byte below, pending/playing
states, initialization failure, and propagation to the menu message, with active
assertions and UBSan at both -O0 and -O2.

### Internal-RAM display-buffer optimization

The display flush callback completes the HAL bitmap write synchronously before
calling `lv_display_flush_ready`, so it cannot overlap that transfer with a
second LVGL render buffer. Internal-RAM boards now use one 10-line RGB565 strip
instead of two 20-line strips. This reduces C6 2.16 draw-buffer allocations from
38,400 to 9,600 bytes (28,800 bytes reclaimed); C6 1.8 saves 22,080 bytes. The
PSRAM ports retain two 40-line strips, and the two-row C6 rotation buffer is
unchanged. Allocation failure stops startup explicitly rather than passing null
buffers into LVGL. No resolution, UI layout, preferences, networking or TLS
configuration changes are involved. This initial display-only update kept the
100-KiB audio limit (reduced only in the latest update above).
Admission failures now log only
the public largest-block byte count and required count for bounded diagnosis.

The headless preview uses actual RGB565, board-style even-area rounding, the
same buffer plan and guard canaries. Complete settings/splash regressions pass
with both the new single strip and the legacy double strips; all captures are
pixel-identical between configurations at 480x480 and 368x448. Native rotation
tests include full-width 10-line strips at the top and bottom, all orientations.
These are host checks, not measurements of C6 frame rate, real heap block size,
DMA/TLS behavior or audibility. The reclaimed allocation size does not guarantee
the real largest free block will exceed the unchanged threshold.
All four PlatformIO firmware builds pass, as do the native notification/audio/
poll/buffer-plan tests plus the complete rotation and settings regressions at
-O0/-O2 with active assertions and UBSan. The initial display-only update still
failed the old admission guard; the later worker-only memory gate and confirmed
manual tone results are documented above.

The original bell PCM source is retained but no longer linked by the player.

## Security boundary and remaining checks

The legacy `https.cpp` still calls `setInsecure()`. **Certificate verification
must be implemented before new real-account/device QA.** This change does not
add another bypass or make real HTTPS requests in tests. It removes raw OAuth
error-body logging and narrows the existing invalid-grant logout classification
to exact structured errors; token storage/rotation and the existing confirmed
rejection logout are otherwise unchanged. No real login was revoked, forced
to expire, read or migrated during development.

Native tests replace network, clock, credential provider, I2C, I2S, heap and
FreeRTOS task functions. Manual tones and startup audibility are confirmed on
one C6 2.16; calibrated volume/noise, actual DMA/heap under sustained TLS load,
long-term stability and automatic alert delivery remain unverified. Do not deliberately exhaust
usage or revoke a live login to test sounds; use the menu's synthetic tone
buttons after an explicitly approved safe firmware/device test.
