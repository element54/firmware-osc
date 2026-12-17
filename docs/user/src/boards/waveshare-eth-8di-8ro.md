# Waveshare ESP32-S3-ETH-8DI-8RO

This page lists the pins OSC offers on the Waveshare
ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO: its eight inputs and
eight relays.

- **Boards**: the ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO have
  the same pins; module ESP32-S3-WROOM-1U-N16R8; `board=esp32-s3-8di-8ro`.
- **Firmware**: flashed with its own release files
  ([getting started](../getting-started/waveshare-eth-8di-8ro.md)), or
  built [as the developer docs say](https://github.com/element54/firmware-osc/blob/main/docs/development/building.md#boards).

## Pins

| On the board | OSRP pins | Use |
| --- | --- | --- |
| Digital inputs DI1–DI8 | 4–11 | Inputs only, with pull-up. An energised input reads `L`, so wire them active low. |
| Relays 1–8 | 49–56 | Outputs only, `H` = relay on. |

Every other GPIO belongs to the board (Ethernet, RS485, LED, clock,
buzzer, SD card).

## The relays

The relays sit on a TCA9554 I/O expander on I2C:

- A chaos input therefore switches the relays within a fraction of a
  millisecond rather than microseconds.
- A write the expander does not take is tried three times at once and
  then again every round.
- If the relays still cannot be switched after a second, the controller
  restarts once, which lets every relay go.

## Ethernet

Its [Ethernet](../using/ethernet.md) chip, a W5500, is on SPI (Waveshare's
wiki page and demo):

| Signal | GPIO |
| --- | --- |
| SCLK | 15 |
| MISO | 14 |
| MOSI | 13 |
| CS | 16 |
| INT | 12 |
| RST | 39 |

No other board's build has Ethernet.
