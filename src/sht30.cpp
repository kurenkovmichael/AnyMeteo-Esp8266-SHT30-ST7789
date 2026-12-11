#include "sht30.h"
#include <Arduino.h>

namespace {

constexpr uint8_t primaryAddress = 0x44;
constexpr uint8_t fallbackAddress = 0x45;
constexpr uint32_t sampleIntervalMs = 2000;
// High-repeatability conversion takes up to 15 ms at 3.3 V. Allow extra time
// for the I2C command attempts after the poll timestamp and for millisecond rounding.
constexpr uint32_t conversionWaitMs = 20;
constexpr uint16_t singleShotHighRepeatabilityNoStretch = 0x2400;
constexpr uint8_t frameSize = 6;
constexpr uint8_t crcPolynomial = 0x31;
constexpr Reading errorReading{ReadingStatus::Error, 0.0f, 0.0f};

uint8_t wordCrc(const uint8_t* word) {
  uint8_t crc = 0xff;
  for (uint8_t byte = 0; byte < 2; ++byte) {
    crc ^= word[byte];
    for (uint8_t bit = 0; bit < 8; ++bit) {
      crc = static_cast<uint8_t>((crc << 1) ^ ((crc & 0x80) ? crcPolynomial : 0));
    }
  }
  return crc;
}

uint16_t readWord(const uint8_t* bytes) {
  return static_cast<uint16_t>((bytes[0] << 8) | bytes[1]);
}

}  // namespace

Sht30::Sht30(TwoWire& wire)
    : wire_(wire), preferredAddress_(primaryAddress), measuringAddress_(primaryAddress) {}

const Reading& Sht30::poll(uint32_t nowMs) {
  const uint32_t elapsedMs = nowMs - startedAtMs_;
  if (phase_ == Phase::Converting) {
    if (elapsedMs >= conversionWaitMs) {
      reading_ = readMeasurement();
      if (reading_.status == ReadingStatus::Valid) {
        preferredAddress_ = measuringAddress_;
      }
      phase_ = Phase::Waiting;
    }
    return reading_;
  }

  if (phase_ == Phase::Waiting && elapsedMs < sampleIntervalMs) {
    return reading_;
  }

  startedAtMs_ = nowMs;
  const uint8_t alternateAddress =
      preferredAddress_ == primaryAddress ? fallbackAddress : primaryAddress;
  if (startMeasurement(preferredAddress_) || startMeasurement(alternateAddress)) {
    phase_ = Phase::Converting;
  } else {
    reading_ = errorReading;
    phase_ = Phase::Waiting;
  }
  return reading_;
}

bool Sht30::startMeasurement(uint8_t address) {
  wire_.beginTransmission(address);
  wire_.write(static_cast<uint8_t>(singleShotHighRepeatabilityNoStretch >> 8));
  wire_.write(static_cast<uint8_t>(singleShotHighRepeatabilityNoStretch & 0xff));
  if (wire_.endTransmission() != 0) {
    return false;
  }
  measuringAddress_ = address;
  return true;
}

Reading Sht30::readMeasurement() {
  if (wire_.requestFrom(measuringAddress_, frameSize) != frameSize) {
    return errorReading;
  }

  uint8_t frame[frameSize];
  for (uint8_t& byte : frame) {
    const int value = wire_.read();
    if (value < 0) {
      return errorReading;
    }
    byte = static_cast<uint8_t>(value);
  }
  if (wordCrc(frame) != frame[2] || wordCrc(frame + 3) != frame[5]) {
    return errorReading;
  }

  constexpr float rawMax = 65535.0f;
  const float temperatureC = -45.0f + 175.0f * (readWord(frame) / rawMax);
  const float humidityPercent = 100.0f * (readWord(frame + 3) / rawMax);
  return {ReadingStatus::Valid, temperatureC, humidityPercent};
}
