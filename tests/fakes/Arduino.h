#pragma once

#include <cstdint>

constexpr uint8_t D4 = 2;
constexpr uint8_t D5 = 14;
constexpr uint8_t D6 = 12;
constexpr uint8_t D7 = 13;
constexpr uint8_t D8 = 15;
constexpr uint8_t OUTPUT = 1;
constexpr uint8_t LOW = 0;
constexpr uint8_t HIGH = 1;

void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
void analogWrite(uint8_t pin, int value);
void delay(unsigned long ms);
