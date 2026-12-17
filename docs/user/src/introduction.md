# Introduction

Open firmware for a slot-car track controller that speaks
[OSRP, the Open Slot Racing Protocol](https://github.com/element54/osrp). It reports the sensors of
an analog track with microsecond timestamps, switches the track power and
other outputs, and cuts the power by itself when a chaos button is pressed
(OSRP chaos inputs). It speaks OSRP over USB, TCP and Bluetooth LE.
SlotPilot talks to it as the connection kind `osrp_serial`, `osrp_tcp` or
`osrp_ble`.
Without a host it runs the track by itself with the configuration a host
set last: track power on, and the chaos buttons switch it off and on
([own operation](using/own-operation.md)).
