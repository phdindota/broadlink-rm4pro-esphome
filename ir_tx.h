#pragma once
#include <Arduino.h>

static void ir_send_raw(const int16_t *data, uint16_t len) {
  analogWriteFrequency(38000);
  for (uint16_t i = 0; i < len; i++) {
    if (data[i] > 0) {
      // mark - carrier on
      analogWrite(4, 128);
      delayMicroseconds(data[i]);
    } else {
      // space - carrier off
      analogWrite(4, 0);
      delayMicroseconds(-data[i]);
    }
  }
  analogWrite(4, 0);
}
