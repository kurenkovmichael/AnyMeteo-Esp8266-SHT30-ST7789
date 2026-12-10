#include "display.h"

#include "display_layout.h"

#include <SPI.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

namespace {

using namespace DisplayLayout;

void command(uint8_t instruction) {
  digitalWrite(dataCommandPin, LOW);
  SPI.write(instruction);
  digitalWrite(dataCommandPin, HIGH);
}

void commandByte(uint8_t instruction, uint8_t parameter) {
  command(instruction);
  SPI.write(parameter);
}

void addressRange(uint8_t instruction, int first, int last) {
  // ESP8266 SPI.writeBytes reads whole words, even for a shorter final transfer.
  alignas(4) const uint8_t data[] = {
      static_cast<uint8_t>(first >> 8), static_cast<uint8_t>(first),
      static_cast<uint8_t>(last >> 8), static_cast<uint8_t>(last)};
  command(instruction);
  SPI.writeBytes(data, sizeof(data));
}

void selectWindow(Rect rect) {
  const int column = rect.x + columnOffset;
  const int row = rect.y + rowOffset;
  addressRange(0x2A, column, column + rect.w - 1);
  addressRange(0x2B, row, row + rect.h - 1);
  command(0x2C);
}

void fill(Rect rect, uint16_t color) {
  constexpr int pixelsPerTransfer = 32;
  alignas(4) uint8_t bytes[2 * pixelsPerTransfer];
  for (int i = 0; i < pixelsPerTransfer; ++i) {
    bytes[2 * i] = color >> 8;
    bytes[2 * i + 1] = color;
  }

  selectWindow(rect);
  int remaining = rect.w * rect.h;
  while (remaining > pixelsPerTransfer) {
    SPI.writeBytes(bytes, sizeof(bytes));
    remaining -= pixelsPerTransfer;
  }
  SPI.writeBytes(bytes, 2 * remaining);
}

void startTransaction() {
  SPI.beginTransaction(SPISettings(spiFrequencyHz, MSBFIRST, SPI_MODE3));
}

class Tile {
 public:
  explicit Tile(Rect rect) : rect_(rect) {
    std::fill(pixels_, pixels_ + rect.w * rect.h, background);
  }

  Rect bounds() const { return rect_; }

  void span(int x, int end, int y, uint16_t color) {
    if (y < rect_.y || y >= rect_.y + rect_.h) {
      return;
    }
    const int first = std::max(x, rect_.x);
    const int last = std::min(end, rect_.x + rect_.w);
    if (first < last) {
      uint16_t* row = pixels_ + (y - rect_.y) * rect_.w;
      std::fill(row + (first - rect_.x), row + (last - rect_.x), color);
    }
  }

  void pixel(int x, int y, uint16_t color) {
    span(x, x + 1, y, color);
  }

  void line(Point from, Point to, uint16_t color) {
    const int dx = abs(to.x - from.x);
    const int dy = -abs(to.y - from.y);
    const int stepX = from.x < to.x ? 1 : -1;
    const int stepY = from.y < to.y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
      pixel(from.x, from.y, color);
      if (from.x == to.x && from.y == to.y) {
        break;
      }
      const int twiceError = 2 * error;
      if (twiceError >= dy) {
        error += dy;
        from.x += stepX;
      }
      if (twiceError <= dx) {
        error += dx;
        from.y += stepY;
      }
    }
  }

  void circle(Point center, int radius, uint16_t color, int inner = 0, bool openRight = false) {
    for (int dy = -radius; dy <= radius; ++dy) {
      for (int dx = -radius; dx <= radius; ++dx) {
        const int distance = dx * dx + dy * dy;
        const bool inOpening = openRight && dx > 0 && abs(dy) <= dx;
        if (distance <= radius * radius && distance >= inner * inner && !inOpening) {
          pixel(center.x + dx, center.y + dy, color);
        }
      }
    }
  }

  void polygon(const Point (&points)[6], uint16_t color) {
    for (int y = rect_.y; y < rect_.y + rect_.h; ++y) {
      int first = width;
      int last = 0;
      for (int i = 0; i < 6; ++i) {
        const Point a = points[i];
        const Point b = points[(i + 1) % 6];
        if ((a.y > y) != (b.y > y)) {
          const int x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
          first = std::min(first, x);
          last = std::max(last, x);
        }
      }
      span(first, last, y, color);
    }
  }

  void write() const {
    selectWindow(rect_);
    alignas(4) uint8_t bytes[2 * tileSize]{};
    for (int y = 0; y < rect_.h; ++y) {
      for (int x = 0; x < rect_.w; ++x) {
        const uint16_t color = pixels_[y * rect_.w + x];
        bytes[2 * x] = color >> 8;
        bytes[2 * x + 1] = color;
      }
      SPI.writeBytes(bytes, 2 * rect_.w);
    }
  }

 private:
  Rect rect_;
  uint16_t pixels_[tileSize * tileSize];
};

template <typename Paint>
void paintTiles(Rect region, Paint paint) {
  for (int y = region.y; y < region.y + region.h; y += tileSize) {
    for (int x = region.x; x < region.x + region.w; x += tileSize) {
      Tile tile({x, y, std::min(tileSize, region.x + region.w - x),
                       std::min(tileSize, region.y + region.h - y)});
      paint(tile);
      tile.write();
    }
  }
}

int scaled(int size, int scale) {
  return (size * scale + 50) / 100;
}

int textWidth(const char* number) {
  int length = -glyphGap;
  for (; *number; ++number) {
    length += (*number == '.' ? decimalWidth : glyphWidth) + glyphGap;
  }
  return length;
}

void paintNumber(Tile& tile, const char* number, Point origin, int scale, uint16_t color) {
  constexpr uint8_t digitMasks[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66,
                                    0x6D, 0x7D, 0x07, 0x7F, 0x6F};
  int advance = 0;
  for (; *number; ++number) {
    const int x = origin.x + scaled(advance, scale);
    const int characterWidth = *number == '.' ? decimalWidth : glyphWidth;
    const Rect bounds = tile.bounds();
    if (x + scaled(characterWidth, scale) >= bounds.x && x < bounds.x + bounds.w) {
      if (*number == '.') {
        tile.circle({x + scaled(4, scale), origin.y + scaled(72, scale)}, scaled(4, scale),
                    color);
      } else {
        const uint8_t mask = *number == '-' ? 0x40 : digitMasks[*number - '0'];
        for (int segment = 0; segment < 7; ++segment) {
          if (mask & (1 << segment)) {
            Point points[6];
            for (int i = 0; i < 6; ++i) {
              points[i] = {x + scaled(segments[segment][i].x, scale),
                           origin.y + scaled(segments[segment][i].y, scale)};
            }
            tile.polygon(points, color);
          }
        }
      }
    }
    advance += characterWidth + glyphGap;
  }
}

void drawHumidity(int humidity, bool valid) {
  char number[4] = "--";
  if (valid) {
    snprintf(number, sizeof(number), "%d", humidity);
  }
  const int numberWidth = scaled(textWidth(number), humidityScale);
  const int x = (width - numberWidth - percentWidth) / 2 + humidityOffsetX;
  const int numberRight = x + numberWidth;
  const int fieldRight = humidityField.x + humidityField.w;
  const int roomForPercent = fieldRight - numberRight - percentMinGap;
  const int percentScale = std::min(100, roomForPercent * 100 / percentMarkWidth);
  const int rightmostPercentX = fieldRight - scaled(percentMarkWidth, percentScale);
  const int percentX = std::min(numberRight + percentGap, rightmostPercentX);
  const int percentBase = humidityField.y + 84;
  const int percentRadius = scaled(4, percentScale);
  const int percentInnerRadius = scaled(2, percentScale);
  const auto percentPoint = [=](int dx, int dy) {
    return Point{percentX + scaled(dx, percentScale), percentBase - scaled(dy, percentScale)};
  };
  paintTiles(humidityField, [&](Tile& tile) {
    paintNumber(tile, number, {x, humidityField.y}, humidityScale, humidityInk);
    tile.circle(percentPoint(4, 25), percentRadius, humidityInk, percentInnerRadius);
    tile.circle(percentPoint(20, 5), percentRadius, humidityInk, percentInnerRadius);
    tile.line(percentPoint(1, 0), percentPoint(23, 31), humidityInk);
    tile.line(percentPoint(2, 0), percentPoint(24, 31), humidityInk);
  });
}

void drawTemperature(int tenths, bool valid) {
  char number[16] = "--.-";
  if (valid) {
    snprintf(number, sizeof(number), "%s%d.%d", tenths < 0 ? "-" : "",
             abs(tenths) / 10, abs(tenths) % 10);
  }
  const int numberWidth = scaled(textWidth(number), temperatureScale);
  const int x = (width - numberWidth - celsiusWidth) / 2 + temperatureOffsetX;
  const int unitsX = x + numberWidth + 6;
  paintTiles(temperatureField, [&](Tile& tile) {
    paintNumber(tile, number, {x, temperatureField.y}, temperatureScale, temperatureInk);
    tile.circle({unitsX + 2, temperatureField.y + 4}, 2, temperatureInk, 1);
    tile.circle({unitsX + 14, temperatureField.y + 11}, 6, temperatureInk, 5, true);
  });
}

void drawError() {
  // 5 x 7 glyphs for SHT30 ERR.
  static constexpr uint8_t glyphs[][7] = {
      {15, 16, 16, 14, 1, 1, 30}, {17, 17, 17, 31, 17, 17, 17},
      {31, 4, 4, 4, 4, 4, 4},     {30, 1, 1, 14, 1, 1, 30},
      {14, 17, 19, 21, 25, 17, 14}, {0, 0, 0, 0, 0, 0, 0},
      {31, 16, 16, 30, 16, 16, 31}, {30, 17, 17, 30, 20, 18, 17},
      {30, 17, 17, 30, 20, 18, 17},
  };
  constexpr int glyphCount = sizeof(glyphs) / sizeof(glyphs[0]);
  constexpr int x = (width - (glyphCount * 6 - 1)) / 2;
  paintTiles(errorField, [](Tile& tile) {
    for (int i = 0; i < glyphCount; ++i) {
      for (int row = 0; row < 7; ++row) {
        for (int col = 0; col < 5; ++col) {
          if (glyphs[i][row] & (16 >> col)) {
            tile.pixel(x + 6 * i + col, errorField.y + 3 + row, errorInk);
          }
        }
      }
    }
  });
}

bool overlaps(Rect a, Rect b) {
  return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

int travel(uint64_t ms, int speed, int offset, int distance) {
  // Milliseconds and pixels per second. Take the modulus before the division.
  return ((ms * speed + 1000 * offset) % (1000 * distance)) / 1000;
}

float phase(uint64_t ms, uint32_t periodMs) {
  constexpr float fullTurn = 6.2831853f;
  return fullTurn * static_cast<float>(ms % periodMs) / periodMs;
}

struct Particle {
  Point center;
  int radius;
};

enum class ParticleKind { Spark, Drop, Snow };

Rect particleBounds(Particle p, ParticleKind kind) {
  const int above = kind == ParticleKind::Drop ? 2 * p.radius : p.radius;
  const int below = kind == ParticleKind::Spark ? 3 : p.radius;
  return {p.center.x - p.radius, p.center.y - above, 2 * p.radius + 1, above + below + 1};
}

void paintParticle(Tile& tile, Particle p, ParticleKind kind) {
  const Point center = p.center;
  switch (kind) {
    case ParticleKind::Spark:
      tile.circle(center, p.radius, sparkInk);
      if (p.radius > 1) {
        tile.line(center, {center.x - 2, center.y + 3}, sparkInk);
      }
      break;
    case ParticleKind::Drop:
      // Widen the tip toward the center before drawing the rounded lower half.
      for (int dy = -2 * p.radius; dy < 0; ++dy) {
        const int halfWidth = p.radius + dy / 2;
        tile.span(center.x - halfWidth, center.x + halfWidth + 1, center.y + dy, dropInk);
      }
      for (int dy = 0; dy <= p.radius; ++dy) {
        const int halfWidth = p.radius - dy * dy / p.radius;
        tile.span(center.x - halfWidth, center.x + halfWidth + 1, center.y + dy, dropInk);
      }
      tile.pixel(center.x - p.radius / 2, center.y, highlightInk);
      break;
    case ParticleKind::Snow: {
      constexpr Point directions[]{{100, 0}, {50, 87}, {-50, 87},
                                   {-100, 0}, {-50, -87}, {50, -87}};
      for (int ray = 0; ray < 6; ++ray) {
        const Point direction = directions[ray];
        tile.line(center, {center.x + p.radius * direction.x / 100,
                           center.y + p.radius * direction.y / 100}, snowInk);
        if (p.radius == flakeRadii[0]) {
          const Point branch{center.x + p.radius * direction.x / 160,
                             center.y + p.radius * direction.y / 160};
          const Point left = directions[(ray + 1) % 6];
          const Point right = directions[(ray + 5) % 6];
          tile.line(branch, {branch.x + p.radius * left.x / 280,
                             branch.y + p.radius * left.y / 280}, snowInk);
          tile.line(branch, {branch.x + p.radius * right.x / 280,
                             branch.y + p.radius * right.y / 280}, snowInk);
        }
      }
      break;
    }
  }
}

template <std::size_t count>
void humidityParticles(Particle (&particles)[count], const int (&columns)[count],
                       HumidityEffect effect, uint64_t ms) {
  for (std::size_t i = 0; i < count; ++i) {
    const bool lower = i % 2 == 1;
    const int baseY = horizontalEdges[lower].y;
    const int x = columns[i];
    if (effect == HumidityEffect::Sparks) {
      const int y = baseY + 34 - travel(ms, 6 + i % 4, i * 9, 31);
      const int sway = lroundf(3 * sinf(phase(ms, sparkSwayPeriodMs) + i));
      particles[i] = {{x + sway, y}, i % 3 == 0 ? 2 : 1};
    } else if (effect == HumidityEffect::Drops) {
      const int y = baseY + 7 + travel(ms, 9 + i % 3, i * 11, 27);
      particles[i] = {{x, y}, 2 + static_cast<int>(i % 3)};
    } else {
      const int y = baseY + (lower ? 12 : 8) + travel(ms, 2 + i % 3, i * 11, 20);
      particles[i] = {{x, y}, i % 4 == 0 ? 3 : 1 + static_cast<int>(i % 2)};
    }
  }
}

void snowParticles(Particle (&particles)[sizeof(flakeColumns) / sizeof(flakeColumns[0])],
                   uint64_t ms) {
  for (std::size_t i = 0; i < sizeof(flakeColumns) / sizeof(flakeColumns[0]); ++i) {
    const int sway = lroundf(2 * sinf(phase(ms, snowSwayPeriodMs) + i));
    const int y = flakeStart + travel(ms, 10 + 4 * (i % 3), i * 43, flakeTravel);
    particles[i] = {{flakeColumns[i] + sway, y}, flakeRadii[i % 3]};
  }
}

uint16_t fogColor(int distance, int reach, bool dense) {
  const int percent = 100 * distance / reach;
  const int stop = percent < fogStops[1] ? 0 : (percent < fogStops[2] ? 1 : 2);
  const int start = fogStops[stop];
  const int range = fogStops[stop + 1] - start;
  const RGB first = fogColors[dense][stop];
  const RGB last = fogColors[dense][stop + 1];
  const int pos = percent - start;
  return rgb565(first.red + (last.red - first.red) * pos / range,
                first.green + (last.green - first.green) * pos / range,
                first.blue + (last.blue - first.blue) * pos / range);
}

void paintFog(Tile& tile, int edge, bool dense) {
  const int reach = dense ? condensationDepth : lightFogDepth;
  const Rect rect = tile.bounds();
  const auto& profile = fogProfile[edge];
  constexpr int intervals = sizeof(fogProfile[0]) / sizeof(fogProfile[0][0]) - 1;
  for (int y = rect.y; y < rect.y + rect.h; ++y) {
    const int distance = edge == 0 ? y : height - 1 - y;
    if (distance >= reach) {
      continue;
    }
    const uint16_t color = fogColor(distance, reach, dense);
    for (int x = rect.x; x < rect.x + rect.w; ++x) {
      const int step = x * intervals / width;
      const int fraction = x * intervals % width;
      const int cutoff = reach + profile[step] +
                         (profile[step + 1] - profile[step]) * fraction / width;
      if (distance < cutoff) {
        tile.pixel(x, y, color);
      }
    }
  }
}

// Rebuild every touched tile from its background and all intersecting particles.
// This restores fog beneath old beads and preserves overlapping flakes.
template <std::size_t count, typename PaintBackground>
void paintParticles(Rect region, ParticleKind kind, bool full,
                    const Particle (&before)[count], const Particle (&after)[count],
                    PaintBackground paintBackground) {
  for (int y = region.y; y < region.y + region.h; y += tileSize) {
    for (int x = region.x; x < region.x + region.w; x += tileSize) {
      const Rect rect{x, y, std::min(tileSize, region.x + region.w - x),
                            std::min(tileSize, region.y + region.h - y)};
      bool dirty = full;
      for (std::size_t i = 0; !dirty && i < count; ++i) {
        const bool moved = before[i].center.x != after[i].center.x ||
                           before[i].center.y != after[i].center.y;
        dirty = moved && (overlaps(rect, particleBounds(before[i], kind)) ||
                          overlaps(rect, particleBounds(after[i], kind)));
      }
      if (!dirty) {
        continue;
      }

      Tile tile(rect);
      paintBackground(tile);
      for (const Particle& particle : after) {
        if (overlaps(rect, particleBounds(particle, kind))) {
          paintParticle(tile, particle, kind);
        }
      }
      tile.write();
    }
  }
}

template <std::size_t count>
void drawHumidityParticles(const int (&columns)[count], HumidityEffect effect, bool changed,
                           uint64_t beforeMs, uint64_t afterMs) {
  Particle before[count];
  Particle after[count];
  humidityParticles(before, columns, effect, beforeMs);
  humidityParticles(after, columns, effect, afterMs);
  const bool dense = effect == HumidityEffect::Condensation;
  const ParticleKind kind = effect == HumidityEffect::Sparks ? ParticleKind::Spark :
                                                              ParticleKind::Drop;
  for (int edge = 0; edge < 2; ++edge) {
    paintParticles(horizontalEdges[edge], kind, changed, before, after, [&](Tile& tile) {
      if (dense) {
        paintFog(tile, edge, true);
      }
    });
  }
}

void drawHumidityEffect(HumidityEffect effect, bool changed, uint64_t beforeMs, uint64_t afterMs) {
  switch (effect) {
    case HumidityEffect::None:
      for (Rect region : horizontalEdges) {
        fill(region, background);
      }
      break;
    case HumidityEffect::LightFog:
      for (int edge = 0; edge < 2; ++edge) {
        paintTiles(horizontalEdges[edge], [edge](Tile& tile) { paintFog(tile, edge, false); });
      }
      break;
    case HumidityEffect::Sparks:
      drawHumidityParticles(sparkColumns, effect, changed, beforeMs, afterMs);
      break;
    case HumidityEffect::Drops:
      drawHumidityParticles(dropColumns, effect, changed, beforeMs, afterMs);
      break;
    case HumidityEffect::Condensation:
      drawHumidityParticles(beadColumns, effect, changed, beforeMs, afterMs);
      break;
  }
}

bool moves(HumidityEffect effect) {
  return effect == HumidityEffect::Sparks || effect == HumidityEffect::Drops ||
         effect == HumidityEffect::Condensation;
}

void drawHeat(uint64_t ms) {
  constexpr int waveCount = sizeof(heatInk) / sizeof(heatInk[0]);
  constexpr int maxPoints = (waveBottom - waveTop) / waveStep + 1;
  uint8_t waveX[waveCount][maxPoints];
  int points[waveCount];
  for (int wave = 0; wave < waveCount; ++wave) {
    const int from = waveTop + wave * 10;
    const int to = waveBottom - wave * 11;
    points[wave] = 0;
    for (int y = from; y <= to; y += waveStep) {
      const float amplitude = 1 + 1.5f * sinf(3.1415927f * (y - from) / (to - from));
      const int sway = lroundf(amplitude * sinf(y / 11.0f - phase(ms, heatPeriodMs) + wave * 1.5f));
      waveX[wave][points[wave]++] = waveLeft + wave * waveSpacing + sway;
    }
  }

  for (int edge = 0; edge < 2; ++edge) {
    // All possible positions of the waves are contained in this narrow corridor.
    const int x = edge == 0 ? heatLeft : width - heatLeft - heatWidth;
    paintTiles({x, waveTop, heatWidth, waveBottom - waveTop + 1}, [&](Tile& tile) {
      const Rect rect = tile.bounds();
      for (int wave = 0; wave < waveCount; ++wave) {
        const int from = waveTop + wave * 10;
        for (int i = 1; i < points[wave]; ++i) {
          const int y = from + waveStep * i;
          if (y < rect.y || y - waveStep >= rect.y + rect.h) {
            continue;
          }
          const Point a{edge == 0 ? waveX[wave][i - 1] : width - 1 - waveX[wave][i - 1],
                        y - waveStep};
          const Point b{edge == 0 ? waveX[wave][i] : width - 1 - waveX[wave][i], y};
          tile.line(a, b, heatInk[wave]);
          if (wave == 1) {
            const int dx = edge == 0 ? 1 : -1;
            tile.line({a.x + dx, a.y}, {b.x + dx, b.y}, heatInk[wave]);
          }
        }
      }
    });
  }
}

void drawTemperatureEffect(TemperatureEffect effect, bool changed, uint64_t beforeMs,
                           uint64_t afterMs) {
  if (effect == TemperatureEffect::Snow) {
    Particle before[sizeof(flakeColumns) / sizeof(flakeColumns[0])];
    Particle after[sizeof(flakeColumns) / sizeof(flakeColumns[0])];
    snowParticles(before, beforeMs);
    snowParticles(after, afterMs);
    for (Rect side : sideEdges) {
      paintParticles(side, ParticleKind::Snow, changed, before, after, [](Tile&) {});
    }
  } else {
    if (changed) {
      for (Rect side : sideEdges) {
        fill(side, background);
      }
    }
    if (effect == TemperatureEffect::HeatWaves) {
      drawHeat(afterMs);
    }
  }
}

}  // namespace

void WeatherDisplay::begin() {
  SPI.begin();
  pinMode(backlightPin, OUTPUT);
  digitalWrite(backlightPin, backlightOn == HIGH ? LOW : HIGH);
  pinMode(dataCommandPin, OUTPUT);
  pinMode(resetPin, OUTPUT);
  digitalWrite(resetPin, LOW);
  // Set the idle clock level during reset because the panel is always selected.
  startTransaction();
  delay(resetPulseMs);
  digitalWrite(resetPin, HIGH);
  delay(resetRecoveryMs);

  command(0x11);  // Sleep out
  delay(sleepOutMs);
  commandByte(0x3A, 0x55);  // 16-bit RGB565
  commandByte(0x36, memoryAccessControl);
  command(invertColors ? 0x21 : 0x20);
  command(0x13);  // Normal display mode
  command(0x29);  // Display on
  delay(displayOnMs);
  fill({0, 0, width, height}, background);
  SPI.endTransaction();

  constexpr int pwmMax = 255;  // Default PWM range in the ESP8266 Arduino core 3.x.
  constexpr int backlightDuty = pwmMax * backlightBrightnessPercent / 100;
  analogWrite(backlightPin, backlightOn == HIGH ? backlightDuty : pwmMax - backlightDuty);
  fieldsDrawn_ = false;
  error_ = false;
  effects_ = {HumidityEffect::None, TemperatureEffect::None};
  animationMs_ = 0;
}

void WeatherDisplay::render(const Reading& reading, const Effects& requested, uint32_t nowMs) {
  const bool valid = reading.status == ReadingStatus::Valid;
  const bool error = reading.status == ReadingStatus::Error;
  const Effects effects = valid ? requested : Effects{HumidityEffect::None, TemperatureEffect::None};
  const int humidity = valid ? std::max(0L, std::min(100L, lroundf(reading.humidityPercent))) : 0;
  const int temperature = valid ? lroundf(reading.temperatureC * 10) : 0;
  const bool redrawHumidity = !fieldsDrawn_ || valid != valid_ || humidity != humidity_;
  const bool redrawTemperature = !fieldsDrawn_ || valid != valid_ ||
                                 temperature != temperatureTenths_;

  const uint32_t elapsedMs = fieldsDrawn_ ? nowMs - lastFrameMs_ : 0;
  const uint64_t beforeMs = animationMs_;
  lastFrameMs_ = nowMs;
  animationMs_ += elapsedMs;
  const bool humidityChanged = effects.humidity != effects_.humidity;
  const bool temperatureChanged = effects.temperature != effects_.temperature;
  const bool updateHumidity = humidityChanged || (elapsedMs != 0 && moves(effects.humidity));
  const bool updateTemperature = temperatureChanged ||
                                 (elapsedMs != 0 && effects.temperature != TemperatureEffect::None);
  if (!redrawHumidity && !redrawTemperature && error == error_ &&
      !updateHumidity && !updateTemperature) {
    return;
  }

  startTransaction();
  if (error_ && !error) {
    fill(errorField, background);
  }
  if (!fieldsDrawn_) {
    fill(separator, separatorInk);
  }
  if (redrawHumidity) {
    drawHumidity(humidity, valid);
  }
  if (redrawTemperature) {
    drawTemperature(temperature, valid);
  }
  if (updateHumidity) {
    drawHumidityEffect(effects.humidity, humidityChanged, beforeMs, animationMs_);
  }
  if (updateTemperature) {
    drawTemperatureEffect(effects.temperature, temperatureChanged, beforeMs, animationMs_);
  }
  if (error && !error_) {
    drawError();
  }
  SPI.endTransaction();

  fieldsDrawn_ = true;
  valid_ = valid;
  error_ = error;
  humidity_ = humidity;
  temperatureTenths_ = temperature;
  effects_ = effects;
}
