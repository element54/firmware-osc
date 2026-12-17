# Troubleshooting

## Getting a Due back

The chip has no fallback of its own: it boots whatever bank GPNVM2 names.
An image that fails before it can count its starts leaves the Due
stuck in it, and so does an erased bank that GPNVM2 points at.

- **Programming port**: `pio run -e due_update -t upload` (or `pio run -t
  upload` for the default build). PlatformIO opens the port at 1200 baud,
  which makes the 16U2 press the chip's ERASE: that erases both banks and
  clears GPNVM1 (perhaps every GPNVM bit, not confirmed); bossac
  (PlatformIO's `tool-bossac`, BOSSA 1.7) then writes bank 0 and sets
  GPNVM1. Whether ERASE also clears GPNVM2 is not proven yet. If the Due
  stays dark after flashing, GPNVM2 still names bank 1, which ERASE
  emptied, and no firmware runs to help. The dependable way out is an SWD
  debugger clearing the bit, e.g. OpenOCD's `at91sam3 gpnvm clr 2`.
  Without one, the update build's image would have to go into both banks
  in the same SAM-BA session, since every 1200-baud touch presses ERASE
  again and empties bank 0 too: the usual upload without its reset
  (`-R`), then, without a new touch, `bossac --port=<port> -U false
  --offset=0x40000 -w -v -b .pio/build/due_update/firmware.bin -R` with a
  bossac that knows `--offset` (see `bossac --help`). Untried.
- **Native port at 1200 baud** (the Arduino core's way into SAM-BA): the
  update build clears GPNVM2 as well as GPNVM1 before resetting into
  SAM-BA, so bossac's image in bank 0 is the one booted. It looks for
  the request in its loop; should the Arduino core's own reset come first
  (250 ms later), GPNVM2 stays as it was: then as above.
