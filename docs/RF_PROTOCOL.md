# RM4 Pro RF (315/433 MHz): how the stock firmware drives the BL3361-1 module

This was reverse engineered on stock firmware by watching the board with a logic probe while Home Assistant's Broadlink
integration sent and learned RF codes, then confirmed on hardware with the `rm4_rf` ESPHome component.
The Broadlink firmware was not decompiled for this.

## Hardware

| Signal | RTL8720CF pin | Notes |
|---|---|---|
| UART to RF module (RTL -> module) | **PA14** (UART0 TX) | 115200 baud, **8E1** |
| UART from RF module (module -> RTL) | **PA13** (UART0 RX) | 115200 8N1. Same net as the `rx0` test pad |
| OOK data | **PA20** | **TX:** the RTL drives it (active high = carrier on). **RX:** the module drives the demodulated data onto it |

- The BL3361-1 has a small MCU in front of a CMOSTEK **CMT2300A**-style transceiver. The register map, the 0x18-0x1F
  frequency bank, the 0x55-0x5F TX bank and the 26 MHz-crystal frequency formula all match.
- The `433_t1`, `433_r1`, `dbg_en` and `rst_433` pads under the radio show no activity in normal operation. They are
  probably used for factory programming.
- The UART pins are *not* PA2/PA3 (UART1) as some module pinouts suggest. UART1 on PA3/PA2 reaches neither line.
- **Boot:** the module powers up already receiving and floods PA20 with noise. The stock firmware sends only `STOP` (0x0E)
  about 3 s after boot. There is no init handshake.

## Frame format (both directions)
```
A5 A5 5A 5A | csum u16 LE | cmd u8 | 06 | len u16 LE | 00 00 | payload[len]
csum = (0xBEAF + sum of all other bytes of the frame) & 0xFFFF
```
The module answers each command with `cmd + 1`, usually with no payload.

| cmd | meaning | payload |
|---|---|---|
| 00 | load radio config | 204 bytes, see below |
| 08 | enter RX | - |
| 0A | enter TX | - |
| 02 | set channel + mode | `<channel index> <mode: 01 RX, 02 TX>` |
| 06 | read RSSI | reply 0x07 carries 1 byte (about 0x14 on a quiet band, above 0x40 with a signal present) |
| 04 | sweep lock (stock learn only) | 1 byte |
| 0E | stop / idle | - |

The stock sequences are:
- **TX:** `00 config`, `0A`, `02 [ch, 02]`, pulses on PA20, `0E`
- **RX/learn:** `00 config`, `08`, `02 [ch, 01]`, module drives PA20, `0E`

## Radio config (cmd 00 payload, 204 bytes)
```
01 C0 00 00 | 95 x (register, value) for CMT2300A registers 0x01..0x5F | 06 02 XX SS 07 01 10 08 01 00
```
- **Frequency bank.** With `t = floor(f * D * 2^20 / 26 MHz)`, where D = 6 for the 315 band and 4 for the 433 band:
  - TX: `0x1C = t >> 20`, `0x1D = t & 0xFF`, `0x1E = (t >> 8) & 0xFF`, `0x1F = ((t >> 16) & 0x0F) | 0x10`.
  - RX (0x18-0x1B): the same with f + 282.6079 kHz (IF). The high nibble of 0x1B is 0x5 for the 315 band and 0x1 for 433.
- **Band registers:** the 315 band uses `0x56=B9 0x57=04 0x5C=B4 0x5D=1E`; the 433 band uses `26 03 8A 18`.
- **SS = channel spacing in 2.5 kHz units** (0x04 = 10 kHz, 0x28 = 100 kHz, 0xC8 = 500 kHz). The final frequency is
  base + channel index x spacing.
- **XX:** 0x0A for 430-434 MHz, 0x0B for 435-439 and 305-315, 0x0C for 316-339. Its meaning is unknown, probably a VCO/PA table.
- **How stock picks base and channel:**
  - TX: 315.x / 433.x MHz are programmed exactly at 100 kHz resolution (SS=0x04, channel 0). Anywhere else, a 1 MHz base is used with SS=0x28 and channel = the 100 kHz remainder.
  - Learn at a known frequency: 315.x / 433.x use a 100 kHz base, SS=0x04 and channel = the 10 kHz remainder. Elsewhere, a 1 MHz base with SS=0x28.

`components/rm4_rf/rm4_rf_config.h` implements this. It reproduces 16 captured TX configs and 5 RX configs byte-for-byte
(`tests/rm4_rf/run.py`).

## Stock frequency limits, and what the hardware can actually do
The stock firmware only accepts **305.0-339.99** and **430.0-439.99 MHz**. That limit is in the RTL firmware, not the radio.
With `allow_out_of_band: true`, the component programmes other frequencies directly. Measured with a receiver about 10 cm away
(near-field, so this shows lock and correct frequency, not range):

| range | TX | RX |
|---|---|---|
| 290-358 MHz (VCO /6) | carrier on frequency (300, 303.875, 345, 350, ...) | decodes OK |
| ~359 to below 380 MHz | **no lock** at 359-361; 362-379 untested | no |
| 380-479 MHz (VCO /4) | carrier on frequency (390, 418, 450, 470, ...) | decodes OK |

The antenna and matching network are tuned for 315/433 MHz, so expect reduced range away from those frequencies.

## Stock learning (python-broadlink `sweep_frequency` / `check_frequency` / `find_rf_packet`)
1. Pass 1 sweeps 305 MHz + 70 x 500 kHz (channel 0x00-0x45, 100 ms each, RSSI polled with cmd 06).
2. Pass 2 sweeps 430 MHz + 20 x 500 kHz.
3. The sweep then narrows around the strongest channel at 100 kHz, then 10 kHz, spacing.
4. cmd 04 locks. `check_frequency` reports the result at 10 kHz resolution.

## Broadlink RF code formats (as stored by Home Assistant)
```
b2 <repeat> <len u16 LE> <pulses> ... 0d 05      433 MHz (stock sends 434.0 MHz), repeat+1 transmissions
d7 <repeat> <len u16 LE> <pulses> ...            315 MHz
b1 c0 <len u16 LE> <freq kHz u32 LE> <pulses> ... 00 05 dc
                                                 RM4 Pro learned code; len counts everything after the 4-byte header.
                                                 The frequency is honoured only with the 0xC0 flags.
pulses: 1 byte = ticks of 269/8192 ms (32.84 us), or 00 hi lo for long values; alternating on/off starting with on.
```
`transmit_broadlink()` accepts all three formats.
