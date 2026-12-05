#pragma once
// Dependency-free builder for the RM4 Pro RF module config (cmd 0x00 payload). Reproduces the
// stock RTL firmware byte-for-byte (validated against captured stock configs: tests/rm4_rf).
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace esphome {
namespace rm4_rf {

static const size_t CONFIG_SIZE = 204;
// Stock radio config captured at 434.0 MHz (checksum-verified). 4-byte header, 95 register/value
// pairs for CMT2300A registers 0x01..0x5F, then a 10-byte trailer. Per-frequency fields are patched.
static const uint8_t CONFIG_TEMPLATE[CONFIG_SIZE] = {
    0x01, 0xC0, 0x00, 0x00, 0x01, 0x66, 0x02, 0xEC, 0x03, 0x1D, 0x04, 0x70, 0x05, 0x80, 0x06, 0x14,
    0x07, 0x08, 0x08, 0x91, 0x09, 0x02, 0x0A, 0x02, 0x0B, 0xD0, 0x0C, 0xAE, 0x0D, 0xE0, 0x0E, 0x35,
    0x0F, 0x00, 0x10, 0x00, 0x11, 0xF4, 0x12, 0x10, 0x13, 0xE2, 0x14, 0x42, 0x15, 0x20, 0x16, 0x21,
    0x17, 0x81, 0x18, 0x42, 0x19, 0xDB, 0x1A, 0x00, 0x1B, 0x1D, 0x1C, 0x42, 0x1D, 0xC4, 0x1E, 0x4E,
    0x1F, 0x1C, 0x20, 0xD3, 0x21, 0x64, 0x22, 0xA0, 0x23, 0x77, 0x24, 0x00, 0x25, 0x00, 0x26, 0x00,
    0x27, 0x00, 0x28, 0x00, 0x29, 0x00, 0x2A, 0x00, 0x2B, 0x29, 0x2C, 0xC0, 0x2D, 0x28, 0x2E, 0x0A,
    0x2F, 0x53, 0x30, 0x17, 0x31, 0x07, 0x32, 0x3C, 0x33, 0x2F, 0x34, 0x00, 0x35, 0x26, 0x36, 0x05,
    0x37, 0x05, 0x38, 0x10, 0x39, 0x08, 0x3A, 0x00, 0x3B, 0xAA, 0x3C, 0x02, 0x3D, 0x00, 0x3E, 0x00,
    0x3F, 0x00, 0x40, 0x00, 0x41, 0x00, 0x42, 0x00, 0x43, 0xD4, 0x44, 0x2D, 0x45, 0x00, 0x46, 0x1F,
    0x47, 0x00, 0x48, 0x00, 0x49, 0x00, 0x4A, 0x00, 0x4B, 0x00, 0x4C, 0x00, 0x4D, 0x00, 0x4E, 0x00,
    0x4F, 0x60, 0x50, 0xFF, 0x51, 0x00, 0x52, 0x00, 0x53, 0x1F, 0x54, 0x10, 0x55, 0x55, 0x56, 0x26,
    0x57, 0x03, 0x58, 0x00, 0x59, 0x03, 0x5A, 0x70, 0x5B, 0x00, 0x5C, 0x8A, 0x5D, 0x18, 0x5E, 0x3F,
    0x5F, 0x7F, 0x06, 0x02, 0x0A, 0x28, 0x07, 0x01, 0x10, 0x08, 0x01, 0x00,
};
static const size_t TRAILER = 194;  // trailer offset: 06 02 XX SS 07 01 10 08 01 00

// 1 Broadlink tick = 269/8192 ms
static constexpr float US_PER_TICK = 269000.0f / 8192.0f;

inline void write_fbank(uint8_t *pl, uint8_t reg0, uint64_t dhz, uint32_t div, uint8_t hi) {
  // f = (N + K/2^20) * 26 MHz / div ; stock firmware truncates. dhz = frequency in 0.1 Hz.
  uint64_t t = dhz * div * (1ULL << 20) / 260000000ULL;
  uint8_t v[4] = {(uint8_t) (t >> 20), (uint8_t) (t & 0xFF), (uint8_t) ((t >> 8) & 0xFF),
                  (uint8_t) (((t >> 16) & 0x0F) | hi)};
  for (size_t j = 0; j < 95; j++) {
    uint8_t a = pl[4 + 2 * j];
    if (a >= reg0 && a < reg0 + 4)
      pl[5 + 2 * j] = v[a - reg0];
  }
}

inline void set_reg(uint8_t *pl, uint8_t reg, uint8_t val) {
  for (size_t j = 0; j < 95; j++)
    if (pl[4 + 2 * j] == reg)
      pl[5 + 2 * j] = val;
}

/// Fill `pl` (204 bytes) for `mhz`; tx selects the TX or RX/learn channel plan.
/// Returns false if the frequency is unsupported. `channel` gets the cmd 0x02 channel index.
/// Stock firmware only allows 305-339.99 / 430-439.99 MHz. With `unlocked`, anything in 280-480 MHz is
/// attempted: below 359 MHz the 315-band settings (VCO /6) are used, above it the 433-band ones (/4).
inline bool build_config(float mhz, bool tx, uint8_t *pl, uint8_t *channel, bool unlocked = false) {
  const bool stock315 = mhz >= 305.0f && mhz < 340.0f;
  const bool stock433 = mhz >= 430.0f && mhz < 440.0f;
  if (!stock315 && !stock433 && !(unlocked && mhz >= 280.0f && mhz < 480.0f))
    return false;
  const bool b315 = mhz < 359.0f;  // VCO /6 locks up to ~358 MHz (measured); above, try /4
  uint32_t base_10khz, spacing;  // spacing in 2.5 kHz units
  uint8_t ch;
  if (tx) {
    uint32_t t = (uint32_t) lroundf(mhz * 10.0f);  // 100 kHz units
    if (t / 10 == 315 || t / 10 == 433) {
      base_10khz = t * 10, ch = 0, spacing = 0x04;
    } else {
      base_10khz = (t / 10) * 100, ch = t % 10, spacing = 0x28;
    }
  } else {
    uint32_t u = (uint32_t) lroundf(mhz * 100.0f);  // 10 kHz units
    if (u / 100 == 315 || u / 100 == 433) {
      base_10khz = (u / 10) * 10, ch = u % 10, spacing = 0x04;
    } else {
      base_10khz = (u / 100) * 100, ch = (u % 100) / 10, spacing = 0x28;
    }
  }
  const uint32_t mhz_int = base_10khz / 100;
  const uint32_t div = b315 ? 6 : 4;
  const uint64_t base_dhz = (uint64_t) base_10khz * 100000ULL;
  memcpy(pl, CONFIG_TEMPLATE, CONFIG_SIZE);
  write_fbank(pl, 0x1C, base_dhz, div, 0x10);                             // TX bank
  write_fbank(pl, 0x18, base_dhz + 2826079ULL, div, b315 ? 0x50 : 0x10);  // RX bank (IF 282.6079 kHz)
  if (b315) {
    set_reg(pl, 0x56, 0xB9), set_reg(pl, 0x57, 0x04), set_reg(pl, 0x5C, 0xB4), set_reg(pl, 0x5D, 0x1E);
  } else {
    set_reg(pl, 0x56, 0x26), set_reg(pl, 0x57, 0x03), set_reg(pl, 0x5C, 0x8A), set_reg(pl, 0x5D, 0x18);
  }
  // stock: 0x0A for 430-434, 0x0B for 435-439 and 305-315, 0x0C for 316-339 (extended by nearest range)
  pl[TRAILER + 2] = (mhz_int >= 380 && mhz_int <= 434) ? 0x0A : (mhz_int >= 435 || mhz_int <= 315) ? 0x0B : 0x0C;
  pl[TRAILER + 3] = spacing;
  *channel = ch;
  return true;
}

/// Decode a Broadlink RF code (b1 = RM4 Pro learned with frequency, b2 = 433 MHz, d7 = 315 MHz)
/// into OOK timings (us, + on / - off), frequency and repeat count. Returns false for unknown types.
inline bool parse_broadlink(const uint8_t *d, size_t n, float *mhz, uint32_t *repeat, std::vector<int32_t> *timings,
                            uint8_t *type_out = nullptr) {
  if (n < 6)
    return false;
  uint8_t type = d[0], rep = d[1];
  uint16_t len = d[2] | (d[3] << 8);
  size_t pos = 4, end = 4u + len < n ? 4u + len : n;
  if (type == 0xB1) {
    if (n < 8)
      return false;
    *mhz = (d[4] | (d[5] << 8) | (d[6] << 16) | ((uint32_t) d[7] << 24)) / 1000.0f;
    pos = 8;
    *repeat = rep & 0x3F;  // 0xC0 = flags (stock only honours the frequency with them set)
  } else if (type == 0xB2) {
    *mhz = 433.92f, *repeat = rep;
  } else if (type == 0xD7) {
    *mhz = 315.0f, *repeat = rep;
  } else {
    return false;
  }
  if (type_out)
    *type_out = type;
  timings->clear();
  bool high = true;
  while (pos < end) {
    uint32_t ticks = d[pos++];
    if (ticks == 0) {
      if (pos + 2 > end)
        break;
      ticks = (d[pos] << 8) | d[pos + 1];
      pos += 2;
    }
    int32_t us = (int32_t) lroundf(ticks * US_PER_TICK);
    timings->push_back(high ? us : -us);
    high = !high;
  }
  return !timings->empty();
}

}  // namespace rm4_rf
}  // namespace esphome
