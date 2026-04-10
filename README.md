# Broadlink RM4 Pro — ESPHome

**First public ESPHome integration for the Broadlink RM4 Pro (BL3357-P / RTL8720CF).**

## Features

- ✅ IR Receive — full protocol decoding via `remote_receiver`
- ✅ IR Transmit — PWM-based 38kHz carrier via custom `ir_tx.h`
- ✅ Physical button (PA19)
- ✅ Status LED (PA07)
- ✅ OTA updates
- 🔧 433MHz RF — raw data on PA20, protocol reverse engineering in progress

## Hardware

| Function | Pin | Notes |
|----------|-----|-------|
| IR TX | PA04 | 38kHz PWM carrier, drives ring of IR LEDs |
| IR RX | PA18 | TSOP-style demodulated IR input |
| Button | PA19 | Physical reset button, active low |
| Status LED | PA07 | Activity indicator |
| RF 433 Data | PA20 | Raw 433MHz receiver output |
| WiFi LED | PA15 | Network status |
| UART2 TX | PA16 | Debug/flash |
| UART2 RX | PA15 | Debug/flash |
| Boot Mode | PA00 | Pull HIGH (3.3V) for download mode |

Board: **RM4_PRO V2.1.6** (2021-08-26)
WiFi Module: **BL3357-P** (Realtek RTL8720CF, AmebaZ2, Cortex-M33 @ 100MHz, 4MB flash)
RF Module: **BL3361-1** (separate MCU, 433MHz transceiver)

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

## LibreTiny Patch

This project includes a critical fix for `wiring_digital.c` that enables `digitalRead()` to work inside GPIO interrupt handlers on RTL8720C. Without this patch, `remote_receiver` cannot decode IR signals. The patch uses `gpio_irq_read()` from the Realtek SDK when the pin is in IRQ mode.

This fix benefits **all** LibreTiny RTL8720C users, not just this project.

## Known Limitations

- **IR TX** uses a custom PWM implementation (`ir_tx.h`) because ESPHome's `remote_transmitter` crashes the MCU
- **433MHz RF** is not yet decoded — the raw receiver outputs constant noise that requires custom signal processing (Ghidra reverse engineering of stock firmware in progress)
- **Web server** component not working on this platform
- ESPHome dashboard shows "unknown board" warnings (cosmetic only)

## Credits

Reverse engineered and developed with ❤️ for the Home Assistant community.
