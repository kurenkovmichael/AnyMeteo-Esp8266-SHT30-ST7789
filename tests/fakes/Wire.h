#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

class TwoWire {
 public:
  struct Transmission {
    uint8_t address;
    std::vector<uint8_t> bytes;
  };

  struct Request {
    uint8_t address;
    uint8_t size;
  };

  uint8_t respondingAddress = 0x44;
  std::vector<uint8_t> response;
  std::vector<Transmission> transmissions;
  std::vector<Request> requests;

  void beginTransmission(uint8_t address) {
    transmissions.push_back({address, {}});
  }

  std::size_t write(uint8_t byte) {
    transmissions.back().bytes.push_back(byte);
    return 1;
  }

  uint8_t endTransmission() {
    return transmissions.back().address == respondingAddress ? 0 : 2;
  }

  uint8_t requestFrom(uint8_t address, uint8_t size) {
    requests.push_back({address, size});
    received_ = address == respondingAddress ? response : std::vector<uint8_t>{};
    readIndex_ = 0;
    return static_cast<uint8_t>(received_.size());
  }

  int read() {
    return readIndex_ < received_.size() ? received_[readIndex_++] : -1;
  }

 private:
  std::vector<uint8_t> received_;
  std::size_t readIndex_ = 0;
};
