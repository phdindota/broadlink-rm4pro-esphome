#include "rm4_rf.h"
#include "rm4_rf_config.h"

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace rm4_rf {

static const char *const TAG = "rm4_rf";

bool RM4RF::load_config_(float mhz, bool tx, uint8_t *channel) {
  uint8_t pl[CONFIG_SIZE];
  if (!build_config(mhz, tx, pl, channel, this->allow_out_of_band_)) {
    ESP_LOGE(TAG, "%.3f MHz is outside 305-339.99 / 430-439.99 MHz (set allow_out_of_band for 280-480)", mhz);
    return false;
  }
  ESP_LOGV(TAG, "config %s %.3f MHz: channel %u, spacing byte 0x%02X", tx ? "TX" : "RX", mhz, *channel, pl[TRAILER + 3]);
  return this->command_(CMD_CONFIG, pl, sizeof(pl));
}

void RM4RF::drain_rx_() {
  uint8_t b;
  while (this->available())
    this->read_byte(&b);
}

bool RM4RF::command_(uint8_t cmd, const uint8_t *payload, uint16_t len, std::vector<uint8_t> *reply,
                     uint32_t timeout_ms) {
  std::vector<uint8_t> f(12 + len);
  f[0] = 0xA5, f[1] = 0xA5, f[2] = 0x5A, f[3] = 0x5A;
  f[6] = cmd, f[7] = 0x06, f[8] = len & 0xFF, f[9] = len >> 8, f[10] = 0, f[11] = 0;
  if (len)
    memcpy(&f[12], payload, len);
  uint32_t sum = 0xBEAF;
  for (size_t i = 0; i < f.size(); i++)
    if (i != 4 && i != 5)
      sum += f[i];
  f[4] = sum & 0xFF, f[5] = (sum >> 8) & 0xFF;

  this->drain_rx_();
  this->write_array(f);
  this->flush();

  // Wait for "A5 A5 5A 5A ck ck (cmd+1) 06 len len 00 00 payload". The module answers 8N1 while we
  // run 8E1 (as the stock firmware does); bytes with a parity error may be dropped by the UART, so
  // a missing reply is logged but not fatal.
  std::vector<uint8_t> buf;
  const uint32_t start = millis();
  while (millis() - start < timeout_ms) {
    uint8_t b;
    while (this->available() && this->read_byte(&b)) {
      buf.push_back(b);
      // resync on header
      while (buf.size() >= 4 && !(buf[0] == 0xA5 && buf[1] == 0xA5 && buf[2] == 0x5A && buf[3] == 0x5A))
        buf.erase(buf.begin());
      if (buf.size() >= 12) {
        uint16_t rlen = buf[8] | (buf[9] << 8);
        if (rlen > 256) {
          buf.erase(buf.begin());
          continue;
        }
        if (buf.size() >= 12u + rlen) {
          uint32_t s = 0xBEAF;
          for (size_t i = 0; i < 12u + rlen; i++)
            if (i != 4 && i != 5)
              s += buf[i];
          bool ok = (s & 0xFFFF) == (uint32_t) (buf[4] | (buf[5] << 8));
          if (ok && buf[6] == (uint8_t) (cmd + 1)) {
            if (reply)
              reply->assign(buf.begin() + 12, buf.begin() + 12 + rlen);
            return true;
          }
          ESP_LOGV(TAG, "unexpected frame cmd %02X (ok=%d) while waiting for %02X", buf[6], ok, cmd + 1);
          buf.erase(buf.begin(), buf.begin() + 12 + rlen);
        }
      }
    }
    delay(1);
  }
  this->replies_missing_++;
  ESP_LOGD(TAG, "no reply to cmd %02X (%" PRIu32 " missing so far)", cmd, this->replies_missing_);
  return reply == nullptr;  // continue on missing ack, fail only when data was needed
}

void RM4RF::release_pin_() {
  // Hand the data pin back to the receive path. pinMode() on RTL8720C removes the pin's IRQ, so the
  // remote_receiver has to re-attach its interrupt. Upstream setup() allocates a new buffer on every
  // call; components/remote_receiver (temporary override) makes it allocate only once.
  this->data_pin_->pin_mode(gpio::FLAG_INPUT);
  if (this->receiver_ != nullptr)
    this->receiver_->setup();
}

void RM4RF::setup() {
  if (this->receiver_ == nullptr) {
    this->data_pin_->setup();
    this->data_pin_->pin_mode(gpio::FLAG_INPUT);
  }
  // The RF module powers up already receiving and floods PA20 with noise; the stock firmware sends
  // STOP ~3 s after boot. Do the same (or switch to our RX config) once the module has booted.
  // 1 s was too early: the module silently ignored the RX config and stayed deaf. Wait 3 s like stock,
  // then send it again at 6 s in case the first was lost.
  this->set_timeout("boot", 3000, [this]() {
    if (this->receive_)
      this->start_rx(this->frequency_);
    else
      this->stop();
  });
  this->set_timeout("boot2", 6000, [this]() {
    if (this->receive_)
      this->start_rx(this->frequency_);
  });
}

void RM4RF::dump_config() {
  ESP_LOGCONFIG(TAG, "RM4 Pro RF:");
  LOG_PIN("  Data pin: ", this->data_pin_);
  ESP_LOGCONFIG(TAG, "  Frequency: %.3f MHz", this->frequency_);
  ESP_LOGCONFIG(TAG, "  Receive: %s", YESNO(this->receive_));
  ESP_LOGCONFIG(TAG, "  Out-of-band: %s", YESNO(this->allow_out_of_band_));
}

bool RM4RF::start_rx(float mhz) {
  uint8_t ch;
  if (!this->load_config_(mhz, false, &ch))
    return false;
  this->command_(CMD_RX, nullptr, 0);
  uint8_t p[2] = {ch, MODE_RX};
  this->command_(CMD_CHANNEL, p, 2);
  this->rx_active_ = true;
  this->rx_frequency_ = mhz;
  ESP_LOGI(TAG, "receiving on %.3f MHz", mhz);
  return true;
}

bool RM4RF::stop() {
  this->command_(CMD_STOP, nullptr, 0);
  this->rx_active_ = false;
  return true;
}

bool RM4RF::resume_rx_() { return this->receive_ ? this->start_rx(this->frequency_) : true; }

bool RM4RF::transmit_raw(const std::vector<int32_t> &timings, float mhz, uint32_t repeat) {
  if (timings.empty())
    return false;
  if (this->rx_active_)
    this->stop();
  uint8_t ch;
  if (!this->load_config_(mhz, true, &ch)) {
    this->resume_rx_();
    return false;
  }
  this->command_(CMD_TX, nullptr, 0);
  uint8_t p[2] = {ch, MODE_TX};
  this->command_(CMD_CHANNEL, p, 2);

  this->data_pin_->pin_mode(gpio::FLAG_OUTPUT);
  this->data_pin_->digital_write(false);
  for (uint32_t r = 0; r <= repeat; r++) {
    for (int32_t t : timings) {
      this->data_pin_->digital_write(t > 0);
      uint32_t us = (uint32_t) std::abs(t);
      // long gaps: keep the watchdog and the network stack alive
      while (us > 20000) {
        delayMicroseconds(10000);
        us -= 10000;
        App.feed_wdt();
      }
      delayMicroseconds(us);
    }
    this->data_pin_->digital_write(false);
    App.feed_wdt();
  }
  this->release_pin_();
  this->command_(CMD_STOP, nullptr, 0);
  ESP_LOGD(TAG, "sent %u timings x%" PRIu32 " on %.3f MHz", (unsigned) timings.size(), repeat + 1, mhz);
  this->resume_rx_();
  return true;
}

bool RM4RF::transmit_broadlink(const std::string &code, uint32_t extra_repeat) {
  std::string s = code;
  if (s.rfind("b64:", 0) == 0)
    s = s.substr(4);
  std::vector<uint8_t> d;
  bool is_hex = s.size() % 2 == 0 && s.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos;
  if (is_hex) {
    d.resize(s.size() / 2);
    parse_hex(s, d.data(), d.size());
  } else {
    d.resize(s.size() * 3 / 4 + 3);
    d.resize(base64_decode(s, d.data(), d.size()));
  }
  if (d.size() < 6) {
    ESP_LOGE(TAG, "code too short");
    return false;
  }
  float mhz;
  uint32_t repeat;
  uint8_t type = 0;
  std::vector<int32_t> timings;
  if (!parse_broadlink(d.data(), d.size(), &mhz, &repeat, &timings, &type)) {
    ESP_LOGE(TAG, "unsupported or empty code (type 0x%02X; IR codes are not handled here)", d[0]);
    return false;
  }
  ESP_LOGD(TAG, "broadlink code type %02X: %.3f MHz, %u timings, repeat %" PRIu32, type, mhz,
           (unsigned) timings.size(), repeat + extra_repeat);
  return this->transmit_raw(timings, mhz, repeat + extra_repeat);
}

int RM4RF::read_rssi() {
  std::vector<uint8_t> r;
  if (!this->command_(CMD_RSSI, nullptr, 0, &r) || r.empty())
    return -1;
  return r[0];
}

}  // namespace rm4_rf
}  // namespace esphome
