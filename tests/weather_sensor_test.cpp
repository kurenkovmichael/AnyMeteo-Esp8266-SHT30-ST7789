#include "sht30.h"
#include "weather.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr uint32_t sampleIntervalMs = 2000;
constexpr uint32_t sensorMaxConversionMs = 15;
constexpr uint32_t conversionWaitMs = 20;

// Known frames with the SHT30 CRC-8 already applied to each two-byte word.
const std::vector<uint8_t> firstFrame{0x66, 0x66, 0x93, 0x99, 0x99, 0xbe};
const std::vector<uint8_t> secondFrame{0x33, 0x33, 0x88, 0x66, 0x66, 0x93};

void assertPair(const Reading& reading, float temperatureC, float humidityPercent) {
  assert(reading.status == ReadingStatus::Valid);
  assert(std::fabs(reading.temperatureC - temperatureC) < 0.001f);
  assert(std::fabs(reading.humidityPercent - humidityPercent) < 0.001f);
}

void firstReadingWaitsForConversionAndCadence() {
  TwoWire wire;
  wire.response = firstFrame;
  Sht30 sensor(wire);
  constexpr uint32_t start = 100;

  const Reading& first = sensor.poll(start);
  assert(first.status == ReadingStatus::Pending);
  assert(wire.transmissions.size() == 1);
  assert(wire.transmissions.front().address == 0x44);
  assert((wire.transmissions.front().bytes == std::vector<uint8_t>{0x24, 0x00}));
  assert(wire.requests.empty());

  const Reading& atSensorMax = sensor.poll(start + sensorMaxConversionMs);
  assert(wire.requests.empty());
  assert(atSensorMax.status == ReadingStatus::Pending);
  const Reading& beforeDeadline = sensor.poll(start + conversionWaitMs - 1);
  assert(wire.requests.empty());
  assert(beforeDeadline.status == ReadingStatus::Pending);
  assertPair(sensor.poll(start + conversionWaitMs), 25.0f, 60.0f);
  assert(wire.requests.size() == 1);
  assert(wire.requests.front().address == 0x44);
  assert(wire.requests.front().size == 6);

  assertPair(sensor.poll(start + sampleIntervalMs - 1), 25.0f, 60.0f);
  assert(wire.transmissions.size() == 1);
  wire.response = secondFrame;
  assertPair(sensor.poll(start + sampleIntervalMs), 25.0f, 60.0f);
  assert(wire.transmissions.size() == 2);
  assert(wire.requests.size() == 1);
  assertPair(sensor.poll(start + sampleIntervalMs + conversionWaitMs), -10.0f, 40.0f);
}

void successfulFallbackAddressRemainsPreferred() {
  TwoWire wire;
  wire.respondingAddress = 0x45;
  wire.response = firstFrame;
  Sht30 sensor(wire);

  assert(sensor.poll(0).status == ReadingStatus::Pending);
  assert(wire.transmissions.size() == 2);
  assert(wire.transmissions[0].address == 0x44);
  assert(wire.transmissions[1].address == 0x45);
  assert((wire.transmissions[1].bytes == std::vector<uint8_t>{0x24, 0x00}));
  assert(sensor.poll(sensorMaxConversionMs).status == ReadingStatus::Pending);
  assert(wire.requests.empty());
  assert(sensor.poll(conversionWaitMs - 1).status == ReadingStatus::Pending);
  assert(wire.requests.empty());
  assertPair(sensor.poll(conversionWaitMs), 25.0f, 60.0f);
  assert(wire.requests.front().address == 0x45);

  wire.response = secondFrame;
  assertPair(sensor.poll(sampleIntervalMs), 25.0f, 60.0f);
  assert(wire.transmissions.size() == 3);
  assert(wire.transmissions.back().address == 0x45);
  assertPair(sensor.poll(sampleIntervalMs + conversionWaitMs), -10.0f, 40.0f);
  assert(wire.requests.back().address == 0x45);

  wire.respondingAddress = 0x44;
  wire.response = firstFrame;
  assertPair(sensor.poll(2 * sampleIntervalMs), -10.0f, 40.0f);
  assert(wire.transmissions.size() == 5);
  assert(wire.transmissions[3].address == 0x45);
  assert(wire.transmissions[4].address == 0x44);
  assertPair(sensor.poll(2 * sampleIntervalMs + conversionWaitMs), 25.0f, 60.0f);
}

void failedCommandsPublishErrorAndRetryOnCadence() {
  TwoWire wire;
  wire.respondingAddress = 0;
  Sht30 sensor(wire);

  assert(sensor.poll(0).status == ReadingStatus::Error);
  assert(wire.transmissions.size() == 2);
  assert(sensor.poll(sampleIntervalMs - 1).status == ReadingStatus::Error);
  assert(wire.transmissions.size() == 2);
  assert(wire.requests.empty());

  wire.respondingAddress = 0x44;
  wire.response = secondFrame;
  assert(sensor.poll(sampleIntervalMs).status == ReadingStatus::Error);
  assertPair(sensor.poll(sampleIntervalMs + conversionWaitMs), -10.0f, 40.0f);
}

void invalidFramesPublishErrorAndRecoverAsAPair() {
  auto badTemperatureCrc = secondFrame;
  badTemperatureCrc[2] ^= 1;
  auto badHumidityCrc = secondFrame;
  badHumidityCrc[5] ^= 1;
  const std::vector<uint8_t> shortFrame(secondFrame.begin(), secondFrame.end() - 1);

  for (const auto& invalid : {shortFrame, badTemperatureCrc, badHumidityCrc}) {
    TwoWire wire;
    wire.response = firstFrame;
    Sht30 sensor(wire);

    sensor.poll(0);
    assertPair(sensor.poll(conversionWaitMs), 25.0f, 60.0f);
    wire.response = invalid;
    assertPair(sensor.poll(sampleIntervalMs), 25.0f, 60.0f);
    assert(sensor.poll(sampleIntervalMs + conversionWaitMs).status == ReadingStatus::Error);
    assert(wire.transmissions.size() == 2);
    assert(wire.requests.size() == 2);

    wire.response = secondFrame;
    assert(sensor.poll(2 * sampleIntervalMs).status == ReadingStatus::Error);
    assert(sensor.poll(2 * sampleIntervalMs + conversionWaitMs - 1).status == ReadingStatus::Error);
    assertPair(sensor.poll(2 * sampleIntervalMs + conversionWaitMs), -10.0f, 40.0f);
  }
}

void conversionSurvivesMillisWrap() {
  TwoWire wire;
  wire.response = firstFrame;
  Sht30 sensor(wire);
  constexpr uint32_t start = UINT32_MAX - 7;

  assert(sensor.poll(start).status == ReadingStatus::Pending);
  assert(sensor.poll(start + 1).status == ReadingStatus::Pending);
  assert(sensor.poll(start + sensorMaxConversionMs).status == ReadingStatus::Pending);
  assert(wire.requests.empty());
  assert(sensor.poll(start + conversionWaitMs - 1).status == ReadingStatus::Pending);
  assert(wire.requests.empty());
  assertPair(sensor.poll(start + conversionWaitMs), 25.0f, 60.0f);
  assert(wire.requests.size() == 1);
}

void samplingSurvivesMillisWrap() {
  TwoWire wire;
  wire.response = firstFrame;
  Sht30 sensor(wire);
  constexpr uint32_t start = UINT32_MAX - 100;

  sensor.poll(start);
  assertPair(sensor.poll(start + conversionWaitMs), 25.0f, 60.0f);
  assertPair(sensor.poll(UINT32_MAX), 25.0f, 60.0f);
  assert(wire.transmissions.size() == 1);
  assertPair(sensor.poll(start + sampleIntervalMs - 1), 25.0f, 60.0f);
  assert(wire.transmissions.size() == 1);
  assertPair(sensor.poll(start + sampleIntervalMs), 25.0f, 60.0f);
  assert(wire.transmissions.size() == 2);
  assert(wire.requests.size() == 1);
  assertPair(sensor.poll(start + sampleIntervalMs + conversionWaitMs), 25.0f, 60.0f);
}

void choosesHumidityFromTheUnroundedReading() {
  using H = HumidityEffect;
  const struct {
    float humidity;
    H expected;
  } cases[] = {
      {34.99f, H::Sparks}, {35.0f, H::None}, {35.01f, H::None},
      {59.99f, H::None}, {60.0f, H::Drops}, {60.01f, H::Drops},
      {74.99f, H::Drops}, {75.0f, H::LightFog}, {75.01f, H::LightFog},
      {84.99f, H::LightFog}, {85.0f, H::Condensation}, {85.01f, H::Condensation},
  };

  for (const auto& test : cases) {
    assert(chooseEffects({ReadingStatus::Valid, 20.0f, test.humidity}).humidity ==
           test.expected);
  }
}

void choosesTemperatureIndependentlyOfHumidity() {
  using T = TemperatureEffect;
  const struct {
    float temperature;
    T expected;
  } cases[] = {
      {14.99f, T::Snow}, {15.0f, T::Snow}, {15.01f, T::None},
      {27.99f, T::None}, {28.0f, T::HeatWaves}, {28.01f, T::HeatWaves},
  };

  for (const auto& test : cases) {
    const Effects effects = chooseEffects({ReadingStatus::Valid, test.temperature, 86.0f});
    assert(effects.humidity == HumidityEffect::Condensation);
    assert(effects.temperature == test.expected);
  }

  const Effects snowOnly = chooseEffects({ReadingStatus::Valid, 15.0f, 45.0f});
  assert(snowOnly.humidity == HumidityEffect::None);
  assert(snowOnly.temperature == T::Snow);
}

void hidesEffectsWhenAPairIsUnavailable() {
  for (const auto status : {ReadingStatus::Pending, ReadingStatus::Error}) {
    const Effects effects = chooseEffects({status, 10.0f, 86.0f});
    assert(effects.humidity == HumidityEffect::None);
    assert(effects.temperature == TemperatureEffect::None);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const bool runAll = argc == 1;
  const bool runSensor = runAll || std::strcmp(argv[1], "sensor") == 0;
  const bool runEffects = runAll || std::strcmp(argv[1], "effects") == 0;
  if (!runSensor && !runEffects) {
    std::fputs("Expected sensor or effects.\n", stderr);
    return 1;
  }
  if (runSensor) {
    firstReadingWaitsForConversionAndCadence();
    successfulFallbackAddressRemainsPreferred();
    failedCommandsPublishErrorAndRetryOnCadence();
    invalidFramesPublishErrorAndRecoverAsAPair();
    conversionSurvivesMillisWrap();
    samplingSurvivesMillisWrap();
  }
  if (runEffects) {
    choosesHumidityFromTheUnroundedReading();
    choosesTemperatureIndependentlyOfHumidity();
    hidesEffectsWhenAPairIsUnavailable();
  }
  std::puts("Weather sensor and effect checks passed.");
}
