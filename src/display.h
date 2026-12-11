#pragma once

#include <stdint.h>

#include "weather.h"

class WeatherDisplay {
 public:
  void begin();
  void render(const Reading& reading, const Effects& effects, uint32_t nowMs);

 private:
  bool fieldsDrawn_ = false;
  bool valid_ = false;
  bool error_ = false;
  int humidity_ = 0;
  int temperatureTenths_ = 0;
  Effects effects_{HumidityEffect::None, TemperatureEffect::None};
  uint32_t lastFrameMs_ = 0;
  uint64_t animationMs_ = 0;
};
