#pragma once

#include <Arduino.h>

namespace DisplayLayout {

constexpr uint8_t dataCommandPin = D8;
constexpr uint8_t resetPin = D4;
constexpr uint8_t backlightPin = D6;
// The ESP8266 hardware SPI uses D5 for SCK and D7 for MOSI. Panel CS is fixed.
constexpr uint32_t spiFrequencyHz = 10000000;
constexpr uint8_t backlightOn = HIGH;
constexpr int backlightBrightnessPercent = 80;
constexpr unsigned long resetPulseMs = 20;
constexpr unsigned long resetRecoveryMs = 120;
constexpr unsigned long sleepOutMs = 120;
constexpr unsigned long displayOnMs = 20;

constexpr int width = 240;
constexpr int height = 240;
constexpr int columnOffset = 0;
constexpr int rowOffset = 0;
constexpr uint8_t memoryAccessControl = 0x00;
constexpr bool invertColors = true;

constexpr uint16_t rgb565(uint8_t red, uint8_t green, uint8_t blue) {
  return ((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3);
}
constexpr uint16_t background = rgb565(0, 0, 0);

struct Rect {
  int x;
  int y;
  int w;
  int h;
};

struct Point {
  int x;
  int y;
};

constexpr int tileSize = 16;
constexpr int humidityInset = 32;
constexpr int humidityOffsetX = 12;
constexpr int temperatureOffsetX = 6;
constexpr Rect humidityField{humidityInset, 54, width - 2 * humidityInset, 87};
constexpr Rect separator{82, 153, 76, 1};
constexpr Rect temperatureField{60, 168, width - 120, 31};
constexpr Rect errorField{85, 211, width - 170, 14};
constexpr uint16_t humidityInk = rgb565(245, 248, 238);
constexpr uint16_t temperatureInk = rgb565(204, 223, 223);
constexpr uint16_t separatorInk = rgb565(53, 86, 80);
constexpr uint16_t errorInk = rgb565(255, 210, 157);

// The segment geometry uses the preview's unscaled 38 x 76 glyph grid.
constexpr int glyphWidth = 38;
constexpr int glyphGap = 6;
constexpr int decimalWidth = 9;
constexpr int humidityScale = 112;
constexpr int temperatureScale = 39;
constexpr int percentGap = 11;
constexpr int percentMinGap = 4;
constexpr int percentMarkWidth = 25;
constexpr int percentWidth = percentGap + percentMarkWidth + 1;
constexpr int celsiusWidth = 24;
constexpr Point segments[7][6] = {
    {{7, 0}, {31, 0}, {36, 4}, {31, 8}, {7, 8}, {2, 4}},
    {{33, 10}, {38, 6}, {38, 33}, {34, 37}, {30, 33}, {30, 14}},
    {{34, 39}, {38, 43}, {38, 70}, {33, 66}, {30, 62}, {30, 43}},
    {{7, 68}, {31, 68}, {36, 72}, {31, 76}, {7, 76}, {2, 72}},
    {{4, 39}, {8, 43}, {8, 62}, {5, 66}, {0, 70}, {0, 43}},
    {{0, 6}, {5, 10}, {8, 14}, {8, 33}, {4, 37}, {0, 33}},
    {{8, 34}, {30, 34}, {34, 38}, {30, 42}, {8, 42}, {4, 38}},
};

constexpr int lightFogDepth = 26;
constexpr int condensationDepth = 41;
constexpr int sideMargin = 4;
constexpr int sideWidth = humidityInset - sideMargin;
constexpr Rect horizontalEdges[] = {
    {0, 0, width, condensationDepth},
    {0, height - condensationDepth, width, condensationDepth},
};
constexpr Rect sideEdges[] = {
    {0, condensationDepth, sideWidth, height - 2 * condensationDepth},
    {width - sideWidth, condensationDepth, sideWidth, height - 2 * condensationDepth},
};
constexpr uint16_t sparkInk = rgb565(255, 196, 107);
constexpr uint16_t dropInk = rgb565(69, 183, 231);
constexpr uint16_t highlightInk = rgb565(199, 240, 255);
constexpr uint16_t snowInk = rgb565(226, 245, 255);
constexpr uint16_t heatInk[] = {rgb565(169, 70, 37), rgb565(226, 117, 50),
                                rgb565(255, 194, 104)};
constexpr int sparkColumns[] = {15, 29, 47, 62, 82, 96, 116, 132, 149, 166, 186, 201, 214, 226};
constexpr int dropColumns[] = {19, 40, 62, 88, 114, 139, 158, 177, 200, 220};
constexpr int beadColumns[] = {12, 22, 38, 57, 82, 100, 119, 140, 159, 179, 205, 217, 229};
constexpr int flakeColumns[] = {12, 21, 14, 228, 219, 225, 13, 21, 227, 216};
constexpr int flakeRadii[] = {8, 4, 5};
constexpr int flakeTravel = 154;
constexpr int flakeStart = 43;
constexpr int waveLeft = 7;
constexpr int waveSpacing = 6;
constexpr int waveTop = 46;
constexpr int waveBottom = 197;
constexpr int waveStep = 3;
constexpr int heatLeft = waveLeft - 3;
constexpr int heatWidth = waveLeft + 2 * waveSpacing + 4 - heatLeft;
constexpr uint32_t sparkSwayPeriodMs = 5700;
constexpr uint32_t snowSwayPeriodMs = 6300;
constexpr uint32_t heatPeriodMs = 3000;

struct RGB {
  uint8_t red;
  uint8_t green;
  uint8_t blue;
};

constexpr int fogStops[] = {0, 28, 66, 100};
constexpr RGB fogColors[2][4] = {
    {{86, 102, 107}, {35, 48, 53}, {11, 16, 19}, {0, 0, 0}},
    {{134, 158, 165}, {68, 95, 105}, {24, 34, 39}, {0, 0, 0}},
};
// The edge profile tapers the gradient. Samples are evenly spaced across the screen.
constexpr int8_t fogProfile[2][17] = {
    {-7, -2, -1, -3, -6, -7, -5, -5, -8, -12, -14, -11, -7, -5, -7, -8, -5},
    {-6, -9, -8, -7, -8, -12, -14, -12, -7, -4, -4, -6, -6, -3, -1, -3, -8},
};

}  // namespace DisplayLayout
