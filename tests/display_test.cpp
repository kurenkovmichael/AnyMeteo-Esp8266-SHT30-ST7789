#include "Arduino.h"
#include "SPI.h"
#include "display.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

constexpr int screenSize = 240;

struct Window {
  int left;
  int top;
  int right;
  int bottom;
};

struct Capture {
  bool dc = false;
  bool spiStarted = false;
  bool transaction = false;
  bool writing = false;
  bool backlightConfigured = false;
  int backlightDuty = 0;
  bool resetLow = false;
  bool resetReleased = false;
  uint8_t command = 0;
  uint8_t pixelFormat = 0;
  uint8_t memoryAccessControl = 0xFF;
  std::size_t written = 0;
  Window window{};
  std::array<uint16_t, screenSize * screenSize> pixels{};
  std::vector<uint8_t> commands;
  std::vector<Window> writes;
};

Capture capture;

uint16_t bigEndian(const uint8_t* bytes) {
  return (static_cast<uint16_t>(bytes[0]) << 8) | bytes[1];
}

std::size_t windowArea() {
  return (capture.window.right - capture.window.left + 1) *
         (capture.window.bottom - capture.window.top + 1);
}

uint16_t pixelAt(int x, int y) {
  return capture.pixels[y * screenSize + x];
}

int litPixels(Window region) {
  int count = 0;
  for (int y = region.top; y <= region.bottom; ++y) {
    for (int x = region.left; x <= region.right; ++x) {
      count += pixelAt(x, y) != 0;
    }
  }
  return count;
}

bool intersects(Window first, Window second) {
  return first.left <= second.right && second.left <= first.right &&
         first.top <= second.bottom && second.top <= first.bottom;
}

constexpr Effects noEffects{HumidityEffect::None, TemperatureEffect::None};
constexpr Window humidityField{32, 54, 207, 140};
constexpr Window temperatureField{60, 168, 179, 198};
constexpr Window errorField{85, 211, 154, 224};

void saveFrame(const char* scene) {
  const char* directory = std::getenv("ANYMETEO_CAPTURE_DIR");
  if (directory == nullptr) {
    return;
  }
  char path[512];
  const int length = std::snprintf(path, sizeof(path), "%s/%s.ppm", directory, scene);
  assert(length > 0 && static_cast<std::size_t>(length) < sizeof(path));
  FILE* file = std::fopen(path, "wb");
  assert(file != nullptr);
  std::fprintf(file, "P6\n%d %d\n255\n", screenSize, screenSize);
  for (uint16_t color : capture.pixels) {
    std::fputc(((color >> 11) & 31) * 255 / 31, file);
    std::fputc(((color >> 5) & 63) * 255 / 63, file);
    std::fputc((color & 31) * 255 / 31, file);
  }
  assert(std::fclose(file) == 0);
}

void testReadings(WeatherDisplay& display) {
  constexpr uint16_t humidityInk = 0xF7DD;
  constexpr uint16_t temperatureInk = 0xCEFB;
  const Reading pending{ReadingStatus::Pending, 0, 0};
  display.render(pending, noEffects, 0);
  assert(litPixels(humidityField) > 400);
  assert(litPixels(temperatureField) > 80);
  assert(litPixels(errorField) == 0);
  assert(pixelAt(85, 96) == humidityInk && pixelAt(85, 57) == 0);
  saveFrame("pending");
  const auto pendingPixels = capture.pixels;

  display.render({ReadingStatus::Valid, -9.4f, 100.0f}, noEffects, 40);
  // The humidity bars start at the new offset and the temperature bar keeps its own offset.
  assert(pixelAt(89, 57) == 0 && pixelAt(95, 57) == humidityInk);
  assert(pixelAt(139, 57) == 0 && pixelAt(145, 57) == humidityInk);
  assert(pixelAt(82, 182) == 0 && pixelAt(88, 182) == temperatureInk && pixelAt(88, 169) == 0);
  saveFrame("100-negative");
  assert(litPixels(errorField) == 0);

  capture.writes.clear();
  display.render({ReadingStatus::Valid, -9.44f, 99.0f}, noEffects, 80);
  assert(!capture.writes.empty());
  for (Window window : capture.writes) {
    assert(intersects(window, humidityField));
    assert(!intersects(window, temperatureField));
  }

  capture.writes.clear();
  display.render({ReadingStatus::Valid, -9.42f, 99.4f}, noEffects, 120);
  assert(capture.writes.empty());

  display.render({ReadingStatus::Error, 0, 0}, noEffects, 160);
  assert(litPixels(errorField) > 85);
  saveFrame("error");
  auto errorPixels = capture.pixels;
  for (int y = errorField.top; y <= errorField.bottom; ++y) {
    for (int x = errorField.left; x <= errorField.right; ++x) {
      errorPixels[y * screenSize + x] = 0;
    }
  }
  assert(errorPixels == pendingPixels);

  display.render(pending, noEffects, 200);
  assert(capture.pixels == pendingPixels);
}

constexpr Window horizontalEdges[]{{0, 0, 239, 40}, {0, 199, 239, 239}};
constexpr Window sides[]{{0, 41, 31, 198}, {208, 41, 239, 198}};
constexpr Window center{32, 41, 207, 198};

bool contains(Window region, Window window) {
  return region.left <= window.left && region.right >= window.right &&
         region.top <= window.top && region.bottom >= window.bottom;
}

void assertLocalAnimation(bool horizontal, bool side) {
  assert(!capture.writes.empty());
  int transferred = 0;
  for (Window w : capture.writes) {
    const bool onHorizontalEdge = horizontal &&
        (contains(horizontalEdges[0], w) || contains(horizontalEdges[1], w));
    const bool onSide = side && (contains(sides[0], w) || contains(sides[1], w));
    assert(onHorizontalEdge || onSide);
    assert(!intersects(w, center));
    transferred += (w.right - w.left + 1) * (w.bottom - w.top + 1);
  }
  assert(transferred < screenSize * screenSize / 4);
}

int changedPixels(const std::array<uint16_t, screenSize * screenSize>& before, Window region) {
  int count = 0;
  for (int y = region.top; y <= region.bottom; ++y) {
    for (int x = region.left; x <= region.right; ++x) {
      count += before[y * screenSize + x] != pixelAt(x, y);
    }
  }
  return count;
}

void testHumidityParticles(WeatherDisplay& display, float humidity, uint16_t ink,
                           const char* scene, uint32_t firstMs) {
  const Reading reading{ReadingStatus::Valid, 22.0f, humidity};
  display.render(reading, chooseEffects(reading), firstMs);
  saveFrame(scene);
  for (Window edge : horizontalEdges) {
    assert(litPixels(edge) > 10);
    bool sawInk = false;
    for (int y = edge.top; y <= edge.bottom; ++y) {
      for (int x = edge.left; x <= edge.right; ++x) {
        sawInk |= pixelAt(x, y) == ink;
      }
    }
    assert(sawInk);
  }
  assert(litPixels(sides[0]) + litPixels(sides[1]) == 0);
  const auto before = capture.pixels;
  capture.writes.clear();
  display.render(reading, chooseEffects(reading), firstMs + 400);
  assertLocalAnimation(true, false);
  assert(changedPixels(before, horizontalEdges[0]) > 10);
  assert(changedPixels(before, horizontalEdges[1]) > 10);
}

void testEffects(WeatherDisplay& display) {
  testHumidityParticles(display, 24.0f, 0xFE2D, "sparks", 240);
  testHumidityParticles(display, 66.0f, 0x45BC, "drops", 700);

  const Reading fogSnow{ReadingStatus::Valid, 12.4f, 79.0f};
  display.render(fogSnow, chooseEffects(fogSnow), 1200);
  saveFrame("fog-snow-1");
  const auto fogFrame = capture.pixels;
  assert(litPixels({0, 0, 239, 22}) > 3000);
  assert(litPixels({0, 26, 239, 40}) == 0);
  assert(litPixels({0, 199, 239, 213}) == 0);
  assert(litPixels(sides[0]) > 50 && litPixels(sides[1]) > 50);

  capture.writes.clear();
  display.render(fogSnow, chooseEffects(fogSnow), 1640);
  saveFrame("fog-snow-2");
  assertLocalAnimation(false, true);
  assert(changedPixels(fogFrame, center) == 0);
  assert(changedPixels(fogFrame, sides[0]) > 50);
  assert(changedPixels(fogFrame, sides[1]) > 50);
  assert(changedPixels(fogFrame, horizontalEdges[0]) == 0);

  const Reading condensationHeat{ReadingStatus::Valid, 31.8f, 92.0f};
  display.render(condensationHeat, chooseEffects(condensationHeat), 1800);
  saveFrame("condensation-heat-1");
  const auto condensationFrame = capture.pixels;
  assert(litPixels({0, 27, 239, 38}) > 800);
  assert(litPixels({0, 201, 239, 212}) > 800);
  assert(litPixels(sides[0]) > 300 && litPixels(sides[1]) > 300);

  capture.writes.clear();
  display.render(condensationHeat, chooseEffects(condensationHeat), 2240);
  saveFrame("condensation-heat-2");
  assertLocalAnimation(true, true);
  assert(changedPixels(condensationFrame, center) == 0);
  for (Window edge : horizontalEdges) {
    assert(changedPixels(condensationFrame, edge) > 10);
    int blueBeadPixels = 0;
    for (int y = edge.top; y <= edge.bottom; ++y) {
      for (int x = edge.left; x <= edge.right; ++x) {
        blueBeadPixels += pixelAt(x, y) == 0x45BC;
      }
    }
    assert(blueBeadPixels > 20);
  }
  assert(changedPixels(condensationFrame, sides[0]) > 200);
  assert(changedPixels(condensationFrame, sides[1]) > 200);

  // The validity check clears both regions even when supplied the last active effects.
  display.render({ReadingStatus::Error, 0, 0}, chooseEffects(condensationHeat), 2280);
  saveFrame("effects-to-error");
  assert(litPixels(horizontalEdges[0]) == 0);
  assert(litPixels(horizontalEdges[1]) == litPixels(errorField));
  assert(litPixels(sides[0]) + litPixels(sides[1]) == 0);
  assert(litPixels(errorField) > 85);
  display.render(condensationHeat, chooseEffects(condensationHeat), 2320);
  assert(litPixels(horizontalEdges[0]) > 0 && litPixels(sides[0]) > 0);
  display.render({ReadingStatus::Pending, 0, 0}, noEffects, 2360);
  assert(litPixels(horizontalEdges[0]) + litPixels(horizontalEdges[1]) == 0);
  assert(litPixels(sides[0]) + litPixels(sides[1]) == 0);
}

void testFullHumiditySnowClearance() {
  capture = Capture{};
  WeatherDisplay display;
  display.begin();
  const Reading reading{ReadingStatus::Valid, 12.4f, 100.0f};
  const Effects effects = chooseEffects(reading);
  display.render(reading, effects, 0);
  const auto initial = capture.pixels;

  constexpr Window leftGap{28, 41, 31, 198};
  constexpr Window rightGap{208, 41, 211, 198};
  constexpr Window percentGap{185, 54, 187, 140};
  for (uint32_t elapsed = 1120; elapsed <= 2240; elapsed += 40) {
    capture.writes.clear();
    display.render(reading, effects, elapsed);
    if (elapsed == 1120) {
      assert(litPixels(percentGap) == 0);
      assert(pixelAt(207, 134) == 0xF7DD);
      saveFrame("100-condensation-snow");
    }
    assert(litPixels(leftGap) == 0 && litPixels(rightGap) == 0);
    assertLocalAnimation(true, true);
    assert(changedPixels(initial, center) == 0);
    assert(litPixels(horizontalEdges[0]) > 3000 && litPixels(horizontalEdges[1]) > 3000);
    assert(litPixels(sides[0]) > 50 && litPixels(sides[1]) > 50);
  }
}

std::array<uint16_t, screenSize * screenSize> animatedFrame(uint32_t startMs, bool animate) {
  capture = Capture{};
  WeatherDisplay display;
  display.begin();
  const Reading reading{ReadingStatus::Valid, 31.8f, 92.0f};
  display.render({ReadingStatus::Pending, 0, 0}, noEffects, startMs);
  if (animate) {
    display.render(reading, chooseEffects(reading), startMs);
    for (uint32_t elapsed = 40; elapsed < 480; elapsed += 40) {
      display.render(reading, chooseEffects(reading), startMs + elapsed);
    }
  }
  capture.writes.clear();
  display.render(reading, chooseEffects(reading), startMs + 480);
  if (animate) {
    assertLocalAnimation(true, true);
  }
  return capture.pixels;
}

void testAnimationRestorationAndRollover() {
  const auto ordinary = animatedFrame(0, true);
  assert(ordinary == animatedFrame(0, false));
  assert(ordinary == animatedFrame(UINT32_MAX - 200, true));
}

}  // namespace

SPIClass SPI;

void pinMode(uint8_t pin, uint8_t mode) {
  assert(mode == OUTPUT);
  if (pin == D6) {
    assert(capture.spiStarted && !capture.backlightConfigured);
    capture.backlightConfigured = true;
  }
}

void analogWrite(uint8_t pin, int value) {
  assert(pin == D6 && capture.backlightConfigured);
  if (value > 0) {
    assert(capture.writes.size() == 1 && capture.written == windowArea());
  }
  capture.backlightDuty = value;
}

void digitalWrite(uint8_t pin, uint8_t value) {
  if (pin == D8) {
    capture.dc = value == HIGH;
  } else if (pin == D4) {
    capture.resetLow |= value == LOW;
    capture.resetReleased |= capture.resetLow && value == HIGH;
  } else {
    analogWrite(pin, value == HIGH ? 255 : 0);
  }
}

void delay(unsigned long) {
}

void SPIClass::begin() {
  capture.spiStarted = true;
}

void SPIClass::beginTransaction(SPISettings settings) {
  assert(capture.spiStarted && !capture.transaction);
  assert(settings.frequency == 10000000 && settings.bitOrder == MSBFIRST);
  assert(settings.mode == SPI_MODE3 && "The ST7789 with fixed CS uses SPI mode 3");
  if (capture.commands.empty()) {
    assert(capture.resetLow && !capture.resetReleased);
  }
  capture.transaction = true;
}

void SPIClass::endTransaction() {
  assert(capture.transaction);
  if (capture.writing) {
    assert(capture.written == windowArea());
  }
  capture.transaction = false;
  capture.writing = false;
}

namespace {

void captureTransfer(const uint8_t* bytes, uint32_t count) {
  assert(capture.transaction && capture.resetReleased);
  if (!capture.dc) {
    assert(count == 1);
    if (capture.writing) {
      assert(capture.written == windowArea());
    }
    capture.command = bytes[0];
    capture.commands.push_back(capture.command);
    capture.writing = capture.command == 0x2C;
    if (capture.writing) {
      assert(0 <= capture.window.left && capture.window.left <= capture.window.right &&
             capture.window.right < screenSize);
      assert(0 <= capture.window.top && capture.window.top <= capture.window.bottom &&
             capture.window.bottom < screenSize);
      capture.writes.push_back(capture.window);
      capture.written = 0;
    }
  } else if (capture.writing) {
    assert(count % 2 == 0 && count <= 2 * screenSize);
    const int width = capture.window.right - capture.window.left + 1;
    for (uint32_t i = 0; i < count; i += 2) {
      assert(capture.written < windowArea());
      const int x = capture.window.left + capture.written % width;
      const int y = capture.window.top + capture.written / width;
      capture.pixels[y * screenSize + x] = bigEndian(bytes + i);
      ++capture.written;
    }
  } else if (capture.command == 0x3A) {
    assert(count == 1);
    capture.pixelFormat = bytes[0];
  } else if (capture.command == 0x36) {
    assert(count == 1);
    capture.memoryAccessControl = bytes[0];
  } else if (capture.command == 0x2A) {
    assert(count == 4);
    capture.window.left = bigEndian(bytes);
    capture.window.right = bigEndian(bytes + 2);
  } else if (capture.command == 0x2B) {
    assert(count == 4);
    capture.window.top = bigEndian(bytes);
    capture.window.bottom = bigEndian(bytes + 2);
  }
}

}  // namespace

void SPIClass::write(uint8_t value) {
  captureTransfer(&value, 1);
}

void SPIClass::writeBytes(const uint8_t* bytes, uint32_t count) {
  // The ESP8266 core reads bulk data in 32-bit words even for a shorter payload.
  assert(count > 1 && count <= 64 && reinterpret_cast<uintptr_t>(bytes) % 4 == 0);
  captureTransfer(bytes, count);
}

int main() {
  WeatherDisplay display;
  capture.pixels.fill(0xFFFF);
  display.begin();
  assert(capture.spiStarted && capture.resetReleased);
  assert(capture.backlightDuty == 204 && "The backlight uses an 80% duty cycle");
  const std::vector<uint8_t> startup{0x11, 0x3A, 0x36, 0x21, 0x13, 0x29, 0x2A, 0x2B, 0x2C};
  assert(capture.commands == startup);
  assert(capture.pixelFormat == 0x55 && capture.memoryAccessControl == 0x00);
  assert(capture.writes.size() == 1);
  assert(windowArea() == screenSize * screenSize);
  assert(std::all_of(capture.pixels.begin(), capture.pixels.end(),
                     [](uint16_t pixel) { return pixel == 0; }));
  std::puts("ST7789 startup and black screen passed");
  testReadings(display);
  std::puts("Pending, valid, locally updated, and error readings passed");
  testEffects(display);
  std::puts("Six effects, local combined animation, and recovery passed");
  testFullHumiditySnowClearance();
  std::puts("100% humidity keeps black margins during condensation and snow");
  testAnimationRestorationAndRollover();
  std::puts("Animation restores the background and survives millis rollover");
}
