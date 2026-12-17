# ESP32-C3 and ESP32-S3

ESP-IDF firmware: GPIO edges stamped in the interrupt (in IRAM, so flash
writes hold up no edge), USB Serial/JTAG,
[Wi-Fi](../using/wifi.md) with a setup access point, TCP on port 7350,
mDNS, [Bluetooth LE](../using/bluetooth.md), storage in NVS, OSRP
settings for the radios, which are switched off while a connection over
another transport is active, Ethernet on boards that have it
([Ethernet](../using/ethernet.md)), [firmware update](../using/update.md) over
OSRP with rollback, and the [own operation](../using/own-operation.md)
without a host.
