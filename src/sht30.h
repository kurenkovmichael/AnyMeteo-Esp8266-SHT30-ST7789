#pragma once

#include <cstdint>
#include <Wire.h>

#include "weather.h"

class Sht30 {
 public:
  explicit Sht30(TwoWire& wire);
  const Reading& poll(uint32_t nowMs);

 private:
  enum class Phase { FirstSample, Converting, Waiting };

  bool startMeasurement(uint8_t address);
  Reading readMeasurement();

  TwoWire& wire_;
  Reading reading_{ReadingStatus::Pending, 0.0f, 0.0f};
  Phase phase_ = Phase::FirstSample;
  uint32_t startedAtMs_ = 0;
  uint8_t preferredAddress_;
  uint8_t measuringAddress_;
};
