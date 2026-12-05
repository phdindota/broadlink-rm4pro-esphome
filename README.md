# Broadlink RM4 Pro — ESPHome

**First public ESPHome integration for the Broadlink RM4 Pro (BL3357-P / RTL8720CF).**

## Features

- ✅ IR Receive — full protocol decoding via `remote_receiver`
- ✅ IR Transmit — PWM-based 38kHz carrier via custom `ir_tx.h`
- ✅ Physical button (PA19)
- ✅ Status LED (PA07)
- ✅ OTA updates
- ✅ 433/315MHz RF — transmit and receive via the `rm4_rf` component (UART link to the RF module + OOK data on PA20), sends Home Assistant Broadlink RF codes as-is

## Hardware

| Function | Pin | Notes |
|----------|-----|-------|
| IR TX | PA04 | 38kHz PWM carrier, drives ring of IR LEDs |
| IR RX | PA18 | TSOP-style demodulated IR input |
| Button | PA19 | Physical reset button, active low |
| Status LED | PA07 | Activity indicator |
| RF data | PA20 | OOK data: RTL drives it for TX, RF module drives it for RX |
| RF module UART | PA14 (TX) / PA13 (RX) | UART0, 115200 8E1, to the BL3361-1 RF module (`rx0` pad = PA13) |
| WiFi LED | PA15 | Network status |
| UART2 TX | PA16 | Debug/flash |
| UART2 RX | PA15 | Debug/flash |
| Boot Mode | PA00 | Pull HIGH (3.3V) for download mode |

Board: **RM4_PRO V2.1.6** (2021-08-26)
WiFi Module: **BL3357-P** (Realtek RTL8720CF, AmebaZ2, Cortex-M33 @ 100MHz, 4MB flash)
RF Module: **BL3361-1** (separate MCU + CMT2300A-style transceiver, 305–339.99 / 430–439.99 MHz on stock firmware)

## Prerequisites

- ESPHome 2024.x or later
- ltchiptool (`pip install ltchiptool`)
- USB-UART adapter (3.3V, e.g. DSD TECH SH-U09C5)
- Python 3.x

## First-Time Flash (UART)

1. Open the RM4 Pro case
2. Connect UART adapter to the WIFI DEBUG header:
   - Adapter TX → pin16 (RX2)
   - Adapter RX → pin17 (TX2)
   - GND → GND
3. Bridge PA00 (pin21) to 3.3V on the debug header
4. Run the ltchiptool command, then power cycle the RM4 Pro:

```bash
ltchiptool flash write -d /dev/ttyUSB0 .esphome/build/broadlink-rm4pro/.pioenvs/broadlink-rm4pro/image_flash_is.0x000000.bin
```

5. Remove PA00 bridge, power cycle — device boots ESPHome

## Installation

```bash
git clone https://github.com/phdindota/broadlink-rm4pro-esphome.git
cd broadlink-rm4pro-esphome
./install.sh
```

Copy `rm4pro.yaml` and `ir_tx.h` to your ESPHome config directory. Update `secrets.yaml`.

## IR Transmit

The built-in `remote_transmitter` component crashes the RTL8720CF due to software carrier generation hitting the watchdog. Instead, use the custom `ir_tx.h` which uses hardware PWM for the 38kHz carrier:

```yaml
button:
  - platform: template
    name: "My Device Power"
    on_press:
      - lambda: |-
          static const int16_t code[] = {
            // paste your captured raw IR timing here
            9000, -4500, 560, -560, ...
          };
          ir_send_raw(code, sizeof(code) / sizeof(code[0]));
```

Capture codes using the `remote_receiver` dump, then replay them with `ir_send_raw()`.

## 315/433MHz RF

The RF module is controlled over UART0 (PA14/PA13) with a small framed protocol: the RTL loads a 204-byte radio config,
selects RX or TX, and the OOK data itself goes over PA20. The `rm4_rf` external component (`components/rm4_rf`)
reimplements what the stock firmware does — byte-for-byte for the radio configs (see `tests/rm4_rf`). Protocol details:
[`docs/RF_PROTOCOL.md`](docs/RF_PROTOCOL.md).

`rm4pro.yaml` includes the RF setup. From Home Assistant:

```yaml
# send a code learned by HA's Broadlink integration (b64, b1/b2/d7 RF codes)
action: esphome.broadlink_rm4pro_send_rf_code
data:
  code: "b64:sgU0AAsgIAsLICALIAsLICALCyALIAsg..."

# send raw OOK timings (us, +on / -off) on any supported frequency
action: esphome.broadlink_rm4pro_send_rf_raw
data: { timings: [350, -1050, 1050, -350], mhz: 433.92, repeat: 5 }

# listen on a frequency; decodes show in the logs (rc_switch) and remote_receiver triggers
action: esphome.broadlink_rm4pro_rf_receive
data: { mhz: 303.875 }
```

Or from lambdas: `id(rf).transmit_broadlink("b64:...")`, `id(rf).transmit_raw(timings, 433.92, repeat)`,
`id(rf).start_rx(315.0)`, `id(rf).stop()`, `id(rf).read_rssi()`.

- Stock frequency range is 305–339.99 and 430–439.99 MHz. `allow_out_of_band: true` (experimental) unlocks
  290–358 and 380–479 MHz (e.g. 300, 303.875, 390, 418 MHz); ~359–380 MHz does not lock. The antenna is tuned for
  315/433, so expect less range far from those.
- The RF module boots in receive mode and floods PA20 with noise; the component sends STOP at boot (like the stock
  firmware) unless `receive: true`.
- `components/remote_receiver` is a **temporary override** of ESPHome's `remote_receiver` (copied from 2026.11.2,
  only `remote_receiver.cpp` changed). Upstream allocates a new buffer every time `setup()` runs, and `rm4_rf` has
  to re-run it after each transmission (on RTL8720C `pinMode()` drops the pin's IRQ), so every RF send leaked
  `buffer_size` bytes. It also fixes two upstream reader bugs that replayed stale packets after a buffer overflow or
  an unterminated packet (old codes decoded again for seconds, or forever). If your ESPHome version differs a lot,
  diff it against upstream first.
- Remotes that rc_switch can't decode (e.g. Manchester-coded doorbells) can be matched in `on_raw`. Example: a
  doorbell with a 500 us half-bit, turned into a string of half-bits and matched on its preamble end + first data
  bits (take the pattern from your own `on_raw` logs):

  ```yaml
  remote_receiver:
    - id: rf_rx
      # ...
      idle: 4ms             # a gap shorter than the default 6 ms ended this doorbell's packets
      buffer_size: 16384
      on_raw:
        - lambda: |-
            if (x.size() < 30) return;
            std::string u;  // '1' / '0' per 500 us of high / low
            for (size_t i = 0; i + 1 < x.size(); i++) {
              uint32_t n = ((uint32_t) std::abs(x[i]) + 250) / 500;
              if (n < 1 || n > 2) break;
              u.append(n, x[i] > 0 ? '1' : '0');
            }
            const size_t pos = u.find("0101011001010110010100101");
            if (pos == std::string::npos || pos > 40) return;
            static uint32_t last = 0;  // one event per press
            if (last != 0 && millis() - last < 3000) { last = millis(); return; }
            last = millis();
            id(doorbell).trigger("pressed");

  event:
    - platform: template
      id: doorbell
      name: "Doorbell"
      device_class: doorbell
      event_types: [pressed]
  ```
- **Build note:** after copying the board files, delete `.esphome/build/<name>/` (or at least `esphome_pch.h.gch`) and the
  PlatformIO ccache — ccache plus ESPHome's precompiled header can keep serving objects built with the old board header
  (symptom: `uart is marked FAILED: SoftwareSerial is not implemented for this chip`).

## LibreTiny Patch

This project includes a critical fix for `wiring_digital.c` that enables `digitalRead()` to work inside GPIO interrupt handlers on RTL8720C. Without this patch, `remote_receiver` cannot decode IR signals. The patch uses `gpio_irq_read()` from the Realtek SDK when the pin is in IRQ mode.

This fix benefits **all** LibreTiny RTL8720C users, not just this project.

## Known Limitations

- **IR TX** uses a custom PWM implementation (`ir_tx.h`) because ESPHome's `remote_transmitter` crashes the MCU
- **RF learning** uses ESPHome's `remote_receiver` (rc_switch/raw dumps) rather than the stock sweep-and-learn flow
- **Web server** component not working on this platform
- ESPHome dashboard shows "unknown board" warnings (cosmetic only)

## Credits

Reverse engineered and developed with ❤️ for the Home Assistant community.
