# Tasks

## File Map

- `src/weather.h` defines reading state, thresholds, and pure effect selection.
- `src/sht30.h` and `src/sht30.cpp` own the nonblocking Wire transaction and paired decoding.
- `tests/weather_sensor_test.cpp` and `tests/fakes/Wire.h` exercise the sensor and model on the host.
- `src/display_layout.h` holds the editable screen geometry and RGB565 palette.
- `src/display.h` and `src/display.cpp` own ST7789 writes and rendering.
- `tests/display_test.cpp`, `tests/fakes/Arduino.h`, and `tests/fakes/SPI.h` exercise the renderer with a host-side display capture.
- `src/main.cpp` wires the modules and owns the frame interval. `README.md` documents the firmware and its settings.

## Global Constraints

- Target PlatformIO `d1_mini` with Arduino ESP8266 and the core Wire and SPI libraries. Use named settings for wiring, timings, thresholds, and layout.
- SHT30 uses D2 SDA, D1 SCL, and 7-bit addresses 0x44 and 0x45. ST7789 uses hardware SPI on D5 SCK and D7 MOSI, D8 DC, D4 RES, and D6 BLK. Display CS is fixed. Configure D6 as output after SPI initialization and start SPI at 10 MHz.
- Use a 240 × 240 RGB565 screen and local display writes. The firmware uses no full-screen framebuffer.
- Poll the sensor about every 2,000 ms and target a 40 ms frame interval. Use rollover-safe elapsed times.
- Use the approved preview at `/private/tmp/anymeteo-preview.0Vp8uN/design.html` as a visual reference. On its 240 px canvas, large segmented humidity begins around y=54, the smaller temperature begins around y=168, and a black margin separates each readout from the edge effects. Light fog reaches roughly 26 px from each horizontal edge and dense condensation reaches roughly 41 px. The firmware build uses only repository sources and the existing PlatformIO environment.

## 1. SHT30 and weather state

Interfaces

- Produces `Reading` with `ReadingStatus` (pending, valid, or error), temperature in °C, and relative humidity in percent (`src/weather.h`).
- Produces `Effects chooseEffects(const Reading& reading)`, returning independent `HumidityEffect` and `TemperatureEffect` selections (`src/weather.h`).
- Produces `Sht30(TwoWire& wire)` and `const Reading& Sht30::poll(uint32_t nowMs)` (`src/sht30.h`). The caller initializes the bus. Polling returns a persistent display state during routine acquisition.

- [x] 1.1 Test and implement the single-shot no-clock-stretch SHT30 transaction. Wait without blocking, validate both CRC-8 bytes in the six-byte response, and publish the converted pair together. Start with 0x44, try the other address within the same acquisition if a command fails, and prefer the last working address on later polls. Show error if neither command succeeds or the selected address returns a short read or bad CRC. Hold error until the next good pair. Name the sampling and conversion timings. Verify: `c++ -std=c++11 -Wall -Wextra -Werror -Itests/fakes -Isrc tests/weather_sensor_test.cpp src/sht30.cpp -o /tmp/anymeteo-weather-test && /tmp/anymeteo-weather-test`. Cover pending, valid, address fallback, consecutive valid samples at 0x45 without false errors, failures, recovery, both CRC bytes, and no early read.
- [x] 1.2 Implement pure effect selection from unrounded measurements. Use sparks below 35% RH, no humidity effect below 60%, drops below 75%, light fog below 85%, and condensation from 85%. Select snow at or below 15.0 °C and heat waves at or above 28.0 °C. Pending and error have no effects. Verify: run the host command in 1.1 with assertions at and around all thresholds and for concurrent active effects.

Stop when the focused host executable passes and tests capture the first measurement, failure, and subsequent recovery without rolling back any sample component.

- Ruling: Project-rule compliance is outside this review because the named index belongs to a repository layout absent from this standalone project. The code review applied the approved task contract and its static checks.
- Ruling: Independent host runtime verification was completed by the spec reviewer. Target compilation belongs to Group 3 and the final gate, display behavior belongs to Group 2, and main-loop integration belongs to Group 3. Physical I²C timing remains unverified because hardware is unavailable.

## 2. ST7789 dashboard

Interfaces

- Consumes `Reading` with `ReadingStatus` (pending, valid, or error), temperature in °C, and relative humidity in percent (`src/weather.h`).
- Consumes `Effects chooseEffects(const Reading& reading)`, returning independent `HumidityEffect` and `TemperatureEffect` selections (`src/weather.h`). The renderer uses the `Effects` result supplied by the caller.
- Produces `void WeatherDisplay::begin()` and `void WeatherDisplay::render(const Reading& reading, const Effects& effects, uint32_t nowMs)` (`src/display.h`). The caller owns the time between frames.

- [x] 2.1 Implement the write-only ST7789 transport and startup using the documented pins, SPI RGB565 transfers and address windows. Expose geometry, sizes, colors, and panel orientation/offset settings where they can be adjusted by hand. Verify: `c++ -std=c++11 -Wall -Wextra -Werror -Itests/fakes -Isrc tests/display_test.cpp src/display.cpp -o /tmp/anymeteo-display-test && /tmp/anymeteo-display-test`. Capture startup and a representative pixel window, including backlight pin ordering and RGB565 byte order.
- [x] 2.2 Draw large centered segment humidity with an integer value and percent sign, and smaller temperature below with one decimal digit and °C. Support `100%`, negative temperatures, pending dashes, and `SHT30 ERR` with dashes on error. Keep field bounds fixed and redraw a field only when its visible content changes. Verify: run the host command in 2.1 with a captured frame for pending, valid at `100%` with negative temperature, and error. Verify that a humidity-only visible change leaves the temperature field untouched.
- [x] 2.3 Implement and clip sparks, drops, light fog, dense condensation with visible beads, snow, and heat waves to their approved regions. On effect changes clear the affected regions and draw their new background. Subsequent animation restores the background under moving elements and updates those regions locally. Verify: run the host command in 2.1 and inspect captured scenes against the preview for the six active effects, including simultaneous fog and snow and simultaneous condensation and heat. Compare two frames of each combined scene to confirm edge updates and identical central pixels. Check that normal frames issue no central-region or full-screen writes and that error removes active effects.

Stop when the host display capture checks pass and the combined scenes meet the fixed field, effect placement, and local-write checks.

- Ruling: Physical panel orientation, backlight, and frame rate require a connected board. Whole-firmware integration belongs to Group 3.
- Ruling: The developer ran the Group 2 host runtime checks and target display-object compile. The spec reviewers independently checked the captured behavior and the code review inspected the recorded results. The full project gate belongs to finalization.
- Ruling: Project-rule compliance is outside this review because the named index belongs to a repository layout absent from this standalone project. The review applied the approved task contract and its static checks.

## 3. Firmware entry point and setup

Interfaces

- Consumes `Sht30(TwoWire& wire)` and `const Reading& Sht30::poll(uint32_t nowMs)` (`src/sht30.h`). The caller initializes the bus. Polling returns a persistent display state during routine acquisition.
- Consumes `Effects chooseEffects(const Reading& reading)`, returning independent `HumidityEffect` and `TemperatureEffect` selections (`src/weather.h`).
- Consumes `void WeatherDisplay::begin()` and `void WeatherDisplay::render(const Reading& reading, const Effects& effects, uint32_t nowMs)` (`src/display.h`). The caller owns the time between frames.

- [x] 3.1 Connect the real Wire and SPI modules in `src/main.cpp`. Render pending frames before the first result and service sensor and animation on independent schedules. Keep the main loop free of measurement delays and allow ESP8266 background work. Verify: build `pio run -e d1_mini` and trace `setup()` and `loop()` to confirm that frames run during conversion and that results pass to the model and renderer even after an error.
- [x] 3.2 Extend `README.md` with the board build and upload commands, rendered states, locations of the pin, interval, threshold, and layout settings, and a short physical bring-up check for screen orientation, backlight, reading, and recovery. Verify: the build command matches 3.1 and the documented paths and settings match the code. Record physical verification separately if the board is unavailable.

Stop after the target firmware builds and the README's settings and bring-up steps match the implemented entry point.

- Ruling: Project-rule compliance is outside this review because the named index belongs to a repository layout absent from this standalone project. The review applied the approved task contract and its static checks.
- Ruling: The developer ran the Group 3 connected-code target build and focused host integration check. The spec reviewer independently checked the linked firmware and reran the focused host check. The code review covered the bounded static delta.
- Ruling: Physical behavior, cadence, and reconnect recovery require a connected board and are outside the current verification scope.
- Ruling: Whole-change review and final project checks belong to finalization.

## Review Focus

- Scheduler rollover enters the normal cadence without blocking. Cover conversion and next-sample elapsed checks across `uint32_t` wrap in task 1.1.
- A value just below a humidity threshold can round up to that threshold on screen. Assert the raw-value selection in task 1.2.
- Returning to pending or error blanks numeric fields and clears both active effect regions. Cover error on an active combined scene in task 2.3.

## Deferred

- None at planning time.
- Ruling: The final review applied the standalone project and OpenSpec contracts. The Arcadia project-rule index does not apply to this repository.

## QA Notes

**What was implemented**

- The SHT30 driver reads and validates a temperature and humidity pair using nonblocking conversion timing, automatic address fallback, and recovery after errors.
- The ST7789 shows humidity first, temperature below, and independent edge effects. The main loop schedules sensor acquisition and display frames independently.

**Critical scenarios to test**

- On a connected D1 mini, check panel orientation and backlight at startup. Confirm the dashes clear after the first valid reading and both fields update together.
- Disconnect and reconnect the sensor. Confirm that the error state clears only after a valid reading, and check that animation continues during conversion.
- Confirm that fog and snow can run together and that condensation and heat can run together without touching the readouts.

**Edge cases and known limitations**

- Host checks cover both address candidates, CRC and short reads, threshold rounding, rollover, local display updates, and overlapping effects.
- A connected board is required to verify I²C electrical behavior, orientation, backlight, reconnect recovery, and achieved frame cadence.

**Test targets**

- `tests/weather_sensor_test.cpp:220` runs the sensor and weather model cases.
- `tests/display_test.cpp:422` runs the display capture cases.
- `src/main.cpp:20` and `src/main.cpp:27` are the physical bring-up entry points.
