# Native rotation and button-safety tests

The tests are independent of Arduino and run on a development computer:

```sh
c++ -std=c++17 -Wall -Wextra -Werror -fsanitize=undefined \
  firmware/tests/rotation_gestures.cpp -o /tmp/clawdmeter-rotation-tests
/tmp/clawdmeter-rotation-tests
```

Alternatively, use `python -m ziglang c++` in place of `c++` if Zig is installed
via the `ziglang` Python package.

Coverage includes standalone BOOT reset on release, release debounce, both
chord-release orders, repeated rotation taps, a long PWR hold, late PMU events,
an entire PWR tap between polls, a chord during BOOT debounce, subsequent normal
button use, `millis()` wraparound, all four display/touch mappings for every
pixel, and two-row rotated flushes at display edges.

These tests never access hardware or erase credentials.
