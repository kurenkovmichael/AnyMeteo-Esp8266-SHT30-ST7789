#pragma once

enum class ReadingStatus { Pending, Valid, Error };

struct Reading {
  ReadingStatus status;
  float temperatureC;
  float humidityPercent;
};

enum class HumidityEffect { None, Sparks, Drops, LightFog, Condensation };
enum class TemperatureEffect { None, Snow, HeatWaves };

struct Effects {
  HumidityEffect humidity;
  TemperatureEffect temperature;
};

namespace WeatherThresholds {

constexpr float noHumidityEffectPercent = 35.0f;
constexpr float dropsPercent = 60.0f;
constexpr float lightFogPercent = 75.0f;
constexpr float condensationPercent = 85.0f;
constexpr float snowC = 15.0f;
constexpr float heatWavesC = 28.0f;

}  // namespace WeatherThresholds

inline Effects chooseEffects(const Reading& reading) {
  Effects effects{HumidityEffect::None, TemperatureEffect::None};
  if (reading.status != ReadingStatus::Valid) {
    return effects;
  }

  if (reading.humidityPercent >= WeatherThresholds::condensationPercent) {
    effects.humidity = HumidityEffect::Condensation;
  } else if (reading.humidityPercent >= WeatherThresholds::lightFogPercent) {
    effects.humidity = HumidityEffect::LightFog;
  } else if (reading.humidityPercent >= WeatherThresholds::dropsPercent) {
    effects.humidity = HumidityEffect::Drops;
  } else if (reading.humidityPercent < WeatherThresholds::noHumidityEffectPercent) {
    effects.humidity = HumidityEffect::Sparks;
  }

  if (reading.temperatureC <= WeatherThresholds::snowC) {
    effects.temperature = TemperatureEffect::Snow;
  } else if (reading.temperatureC >= WeatherThresholds::heatWavesC) {
    effects.temperature = TemperatureEffect::HeatWaves;
  }

  return effects;
}
