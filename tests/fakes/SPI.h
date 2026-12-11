#pragma once

#include <cstdint>

constexpr uint8_t MSBFIRST = 1;
constexpr uint8_t SPI_MODE0 = 0;
constexpr uint8_t SPI_MODE3 = 0x11;

struct SPISettings {
  SPISettings(uint32_t frequency, uint8_t bitOrder, uint8_t mode)
      : frequency(frequency), bitOrder(bitOrder), mode(mode) {}

  uint32_t frequency;
  uint8_t bitOrder;
  uint8_t mode;
};

class SPIClass {
 public:
  void begin();
  void beginTransaction(SPISettings settings);
  void endTransaction();
  void write(uint8_t value);
  void writeBytes(const uint8_t* bytes, uint32_t count);
};

extern SPIClass SPI;
