#pragma once

#include <string>
#include <vector>

#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"

namespace esphome {
namespace rm4_rf {

// RF module command codes (RTL -> RF; the module answers with cmd + 1).
enum Cmd : uint8_t {
  CMD_CONFIG = 0x00,   // payload: 204-byte radio config
  CMD_CHANNEL = 0x02,  // payload: {channel index, mode}
  CMD_LOCK = 0x04,     // sweep lock (seen during stock learn, not used here)
  CMD_RSSI = 0x06,     // reply 0x07 carries 1 RSSI byte
  CMD_RX = 0x08,
  CMD_TX = 0x0A,
  CMD_STOP = 0x0E,
};
enum Mode : uint8_t { MODE_RX = 0x01, MODE_TX = 0x02 };

class RM4RF : public Component, public uart::UARTDevice {
 public:
  void set_data_pin(InternalGPIOPin *pin) { this->data_pin_ = pin; }
  void set_frequency(float mhz) { this->frequency_ = mhz; }
  void set_receive(bool receive) { this->receive_ = receive; }
  void set_receiver(Component *receiver) { this->receiver_ = receiver; }
  void set_allow_out_of_band(bool allow) { this->allow_out_of_band_ = allow; }

  void setup() override;
  void dump_config() override;
  float get_setup_priority() const override { return setup_priority::DATA; }

  /// Put the radio in receive mode on `mhz` (PA20 then carries demodulated data for remote_receiver).
  bool start_rx(float mhz);
  /// Stop RX/TX (radio idle).
  bool stop();
  /// Transmit OOK timings (us; positive = carrier on, negative = off), `repeat` extra times.
  bool transmit_raw(const std::vector<int32_t> &timings, float mhz, uint32_t repeat = 0);
  /// Transmit a Broadlink RF code as stored by Home Assistant ("b64:..." / base64 / hex).
  /// Handles b1 (frequency in code), b2 (433 MHz) and d7 (315 MHz) packets.
  bool transmit_broadlink(const std::string &code, uint32_t extra_repeat = 0);
  /// Read the RSSI byte (only meaningful while receiving). Returns -1 on error.
  int read_rssi();

  float get_frequency() const { return this->frequency_; }
  bool get_receive() const { return this->receive_; }

 protected:
  bool load_config_(float mhz, bool tx, uint8_t *channel);
  bool command_(uint8_t cmd, const uint8_t *payload, uint16_t len, std::vector<uint8_t> *reply = nullptr,
                uint32_t timeout_ms = 60);
  void drain_rx_();
  bool resume_rx_();
  void release_pin_();

  InternalGPIOPin *data_pin_{nullptr};
  Component *receiver_{nullptr};  // remote_receiver sharing data_pin_
  float frequency_{433.92f};
  bool receive_{true};
  bool allow_out_of_band_{false};
  bool rx_active_{false};
  float rx_frequency_{0};
  uint32_t replies_missing_{0};
};

}  // namespace rm4_rf
}  // namespace esphome
