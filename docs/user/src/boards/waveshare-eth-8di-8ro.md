# Waveshare ESP32-S3-ETH-8DI-8RO

**Waveshare ESP32-S3-ETH-8DI-8RO and ESP32-S3-POE-ETH-8DI-8RO** (the same
pins; module ESP32-S3-WROOM-1U-N16R8; `board=esp32-s3-8di-8ro`): flashed with its own release files
([getting started](../getting-started/waveshare-eth-8di-8ro.md)), or built [as the developer docs say](https://github.com/element54/firmware-osc/blob/main/docs/development/building.md#boards),
it offers its digital inputs DI1–DI8 as pins 4–11 (inputs only, with
pull-up; an energised input reads `L`, so wire them active low) and its
relays 1–8 as pins 49–56 (outputs only, `H` = relay on), which sit on a
TCA9554 I/O expander on I2C. A chaos input therefore switches the relays
within a fraction of a millisecond rather than microseconds. A write the
expander does not take is tried three times at once and then again
every round; if the relays still cannot be switched after a second, the
controller restarts once, which lets every relay go.
Every other GPIO belongs to the board (Ethernet, RS485, LED, clock,
buzzer, SD card). Its [Ethernet](../using/ethernet.md) chip, a W5500, is on SPI: SCLK
GPIO 15, MISO 14, MOSI 13, CS 16, INT 12, RST 39 (Waveshare's wiki page and
demo). No other board's build has Ethernet.
