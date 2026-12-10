#include <Arduino.h>
#include <Wire.h>

#include "display.h"
#include "sht30.h"

namespace {

constexpr uint8_t sensorSdaPin = D2;
constexpr uint8_t sensorSclPin = D1;
constexpr uint32_t frameIntervalMs = 40;
constexpr Reading pendingReading{ReadingStatus::Pending, 0.0f, 0.0f};

Sht30 sensor(Wire);
WeatherDisplay display;
uint32_t lastFrameMs = 0;

}  // namespace

void setup() {
  Wire.begin(sensorSdaPin, sensorSclPin);
  display.begin();
  lastFrameMs = millis();
  display.render(pendingReading, chooseEffects(pendingReading), lastFrameMs);
}

void loop() {
  const uint32_t nowMs = millis();
  const Reading& reading = sensor.poll(nowMs);
  if (nowMs - lastFrameMs >= frameIntervalMs) {
    lastFrameMs = nowMs;
    display.render(reading, chooseEffects(reading), nowMs);
  }
  yield();
}
