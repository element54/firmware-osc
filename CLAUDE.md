# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project

OSC (Open Slot Central) is open firmware for a slot-car track controller that speaks OSRP, the Open Slot Racing Protocol. It is C++17 with ESP-IDF on the ESP32-C3 (the first board) and the ESP32-S3, with PlatformIO and the Arduino core on the Arduino Due, and with PlatformIO and the Arduino-Pico core on the Raspberry Pi Pico 2 and Pico 2 W. Race management software such as SlotPilot (https://github.com/element54/slotpilot) talks to it over USB, TCP (Wi-Fi; Ethernet on the Waveshare board) or Bluetooth LE (ESP32-C3, ESP32-S3, Pico 2 W). `README.md` is a short overview: what OSC is, the boards in a line each, links to the handbook and the port READMEs, the licence. The user documentation is the handbook in `docs/user/` (below); each port's `ports/<maker>/<port>/README.md` is a short pointer to the handbook and to `docs/development/`; `docs/development/` (plain Markdown, not in the book) has the developer docs: the guides (getting started, building and flashing from source, tests, releases) and how the code works, per area (see "Where the internals are described"). Keep the docs where they belong when changing a port or the core.

The user handbook is an mdBook in `docs/user/` (`book.toml`, pages in `src/`, `SUMMARY.md` the outline), in English, for hobbyists who build a controller from an off-the-shelf board and for firmware developers; wiring is shown as pin tables only. The pages per topic are in `src/using/` (own operation, Wi-Fi, Ethernet, Bluetooth LE, the board's button and settings, firmware update with a section per port, …), the pin tables in `src/boards/`, flashing and the USB connection per board in `src/getting-started/`; `src/reference/licences.md` takes in `THIRD-PARTY.md` with `{{#include}}` between its `ANCHOR` comments, so that file's links are absolute URLs.

- `osrp/` is a Git submodule with the OSRP specification and its test vectors: the only source of truth, against which this firmware and every host are tested. A protocol change is made in the specification first (commit and push in its repository), then the submodule commit is committed here with the firmware change.
- `lib/osc-core/` is the OSC core: logic shared by ports goes there, test-first, not into a port; it must stay free of any SDK. `host/` has its tests and the simulator `osc_sim`.
- Ports live in `ports/<maker>/<port>/`: `espressif/esp32`, `arduino/due`, `raspberrypi/pico2`. A new board goes into the port of its chip where it can, a new port into its maker's folder.

## Where the internals are described

How the code works is described per area in `docs/development/` (for people and for Claude; `README.md` there is the index). Five guides walk people through the work around the code:

- `docs/development/getting-started.md`: the tools, the clone with its submodule, the first host build and tests, the simulator.
- `docs/development/building.md`: building and flashing each port from source (ESP-IDF, PlatformIO), consoles, flash layouts, the Waveshare build and the Due's `due_update`.
- `docs/development/testing.md`: the host tests against the OSRP test vectors, how they and the simulator are built, what CI runs.
- `docs/development/releasing.md`: `VERSION`, the tag, the release workflow and its files, the changelog and the handbook online.
- `docs/development/adding-a-port.md`: a new board in an existing port, a new port, and the docs a board needs.

The areas:

- `docs/development/layout.md`: the folders of the repository and where a new board or port goes.
- `docs/development/core.md`: the OSC core: the OSRP submodule, `osc::Device` (connections, HELLO, commands, ticks, inputs, events, features and settings, storage keys) and the helpers every port shares.
- `docs/development/own-operation.md`: host operation, chaos inputs and the own operation without a host.
- `docs/development/connections.md`: connections per transport, the radio and Ethernet settings, `RadioPlan`, the Bluetooth LE pairing rule.
- `docs/development/update.md`: firmware update over OSRP in the core, the rule that keeps a firmware on trial, the image mark.
- `docs/development/port-esp32.md`: the ESP-IDF firmware: tasks and queues, Wi-Fi and the setup page, radios, pins and boards, TCP, Bluetooth LE (NimBLE), the BOOT button, OTA update and rollback, restarts and panics, the Waveshare board and Ethernet.
- `docs/development/port-pico2.md`: the Pico 2 and Pico 2 W firmware: environments, pins, USB, flash and storage, update (A/B, try before you buy), the two cores of the Pico 2 W, Wi-Fi, Bluetooth LE (BTstack).
- `docs/development/port-arduino-due.md`: the Arduino Due firmware: the loop and inputs, USB, storage in flash, the build `due_update` and its boot trial.

Before changing code, read the file of the area the task touches. **Every change updates, where it is affected, the matching file in `docs/development/` and the handbook (`docs/user/`), together with the code.**

## Commands

Host tests and simulator, from the repo root:

```sh
cmake -S host -B build/osc-host
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
build/osc-host/osc_sim [port]     # OSRP on TCP, default port 7350
```

Handbook and link check, from the repo root (the installed `mdbook` 0.5.4 and `lychee` 0.24.2, the versions CI installs):

```sh
mdbook build docs/user   # into docs/user/book/ (git-ignored)
lychee '*.md' 'docs/**/*.md' 'ports/*/*/README.md' 'docs/user/book/**/*.html'   # links and anchors, offline (lychee.toml); after mdbook build
tools/pages.sh build dev <out-dir>   # the online handbook of dev/, as GitHub Pages gets it (or vX.Y.Z: vX.Y/ and latest/)
```

`.github/workflows/pages.yml` publishes the handbook on GitHub Pages (https://element54.github.io/firmware-osc/, branch `gh-pages`, one commit pushed with `--force-with-lease`) through `tools/pages.sh`: every push to `main` as `dev/` (with the notice of the development version, `docs/user/online/dev-notice.js`), every release, called by `release.yml` after publishing, as `vX.Y/` and, unless it is a pre-release, `latest/`, which never goes back to an older version; the root leads to `latest/`, or to `dev/` while there is no release.

Firmware: ESP-IDF 6.1, installed under `/opt/esp-idf` on the development machine:

```sh
. /opt/esp-idf/export.sh
cd ports/espressif/esp32
idf.py set-target esp32c3 build     # or esp32s3; a new target starts the build afresh
```

Arduino Due firmware: PlatformIO, which fetches the toolchain and the Arduino core itself:

```sh
cd ports/arduino/due
pio run                                       # build the default environment, `due`
pio run -e due_update                         # the build with firmware update over OSRP
pio run -t upload --upload-port /dev/ttyACM0  # flash through the programming port
```

Raspberry Pi Pico 2 and Pico 2 W firmware: PlatformIO again (platform and Arduino-Pico pinned in `platformio.ini`; on the development machine already installed, so nothing is fetched):

```sh
cd ports/raspberrypi/pico2
pio run                      # build both environments
pio run -e pico2w -t upload  # flash over USB, or copy .pio/build/<env>/firmware.uf2 in BOOTSEL mode
```

A board without the A/B partition table gets `.pio/build/<env>/install.uf2` once (BOOTSEL drive); `update.bin` is the image a host sends with `UPDATE` (`firmware.bin`/`firmware.uf2` are for flashing by hand).

`.github/workflows/ci.yml` runs on every push to a branch and every pull request, and is called by the release workflow (`workflow_call`; a version tag gets its CI there, not twice): the host tests (job `host`), the handbook built and its links checked (job `handbook`: mdBook 0.5.4 and lychee 0.24.2, the same versions as `pages.yml`), the ESP32 firmware built in the `espressif/idf` image (job `firmware-esp32`, a matrix of ESP32-C3, ESP32-S3 and one entry per board; `idf.py … build merge-bin`, so `merged-binary.bin` too) and the PlatformIO firmware (job `firmware-platformio`, a matrix of the Due's `due` and `due_update` and the Pico's `pico2` and `pico2w`; for the Pico `firmware.uf2`, `install.uf2` and `update.bin` too), binaries kept as artifacts (one per matrix entry, a missing file failing the upload); it runs with `contents: read` only, a new push to a pull request cancels the run still going there (pushes never cancel or wait for one another; the concurrency group starts with a fixed `ci-`, since `github.workflow` in a called workflow is the caller's name); its actions are pinned by commit SHA (the image by digest, PlatformIO by exact version) and Dependabot (`.github/dependabot.yml`) updates the actions monthly in one grouped PR.

`.github/workflows/release.yml` runs on a pushed tag `v*`: job `version` checks the tag is `v` + `VERSION` (SemVer), job `build` calls `ci.yml` (everything must pass), job `files` downloads its artifacts (`osc-*`, the same run) and names the files to flash `osc-<version>-<board>…` with the board as in `board=` (ESP32 `-full.bin` merged for offset 0, `-update.bin` the app, `-parts.zip` the pieces with `flash_args`; Due `arduino-due.bin`, `arduino-due-update.bin`; Pico `-install.uf2`, `-update.bin`, `.uf2`), adds `THIRD-PARTY.md`, `osc-<version>-licenses.zip` (`THIRD-PARTY.md`, `LICENSE`, `licenses/`) and `SHA256SUMS`, and keeps them as the artifact `release`; job `publish`, only for a pushed tag and the only job with `contents: write`, makes the GitHub release with `gh release create` (the notes are the version's section of `CHANGELOG.md`, cut by `tools/release-notes.sh`; job `version` fails early when the section is missing, a dry run only warns; a prerelease when the tag has a `-`); job `pages` then calls `pages.yml` for the version's handbook. Run by hand (`workflow_dispatch`) it is a dry run: everything but `publish`. An artifact name in `ci.yml` or a file the release takes changes in both workflows together.

Changelog, from the repo root (git-cliff 2.x, `cliff.toml`: Keep a Changelog groups from the Conventional Commits; only `feat`, `fix`, `perf` and breaking changes are listed; the first release gets the summary written in `cliff.toml` instead of its commits, a placeholder until it is rewritten before that release):

```sh
git-cliff -o CHANGELOG.md                  # regenerate the changelog from the commits; never edit it by hand
git-cliff --tag vX.Y.Z -o CHANGELOG.md     # before tagging a release: the new commits under that version
tools/release-notes.sh <version>           # the release notes of a version (e.g. 0.2.0) from CHANGELOG.md, as the release publishes them
```

Releases: set `VERSION`, run `git-cliff --tag v<version> -o CHANGELOG.md`, commit both, tag `v<version>` on that commit and push the tag; nothing else publishes. Until the first release the README links the handbook's `dev/`; with the first release switch that link to https://element54.github.io/firmware-osc/latest/. `THIRD-PARTY.md` lists the code of others in each image (checked against ESP-IDF 6.1.1, the pinned components, the Arduino SAM core 1.6.12 and Arduino-Pico 6.0.0) with the texts in `licenses/`: check it again when one of those versions changes or a port links another part of its SDK.

## Conventions

- Everything checked in is in English: code comments, docs, commit messages.
- Licence MIT (`LICENSE`, “The OSC contributors”; GPL-3.0-or-later before 2026-12-16); every source file, CMake and PlatformIO files included, starts with `SPDX-License-Identifier: MIT`.
- Versions follow SemVer 2.0.0, set only in the file `VERSION` at the root (read by `ports/espressif/esp32/CMakeLists.txt` as `PROJECT_VER`, by `ports/version.py`, a pre script of both PlatformIO ports, as `OSC_VERSION`, and by `host/CMakeLists.txt` for the simulator, which appends `-sim`); before 1.0.0 a breaking change raises MINOR.
- Commit messages follow Conventional Commits 1.0.0 (`feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `build`, `ci`, `chore`, `style`); scopes: `core` (the OSC core in `lib/osc-core`), `esp32` (the ESP-IDF firmware), `arduino-due` (the Arduino Due firmware), `pico2` (the Raspberry Pi Pico 2 and Pico 2 W firmware), `host` (host tests and simulator in `host/`).
- Test-driven: the core has no hardware code, so its behaviour is built test-first on the host. Only the ESP-IDF, Arduino and Arduino-Pico glue is tried on a board.

## Naming rule and local notes

- **Nothing checked in may name or point to the third-party race software or the controller hardware and firmware named in the local notes.** This holds also where OSC runs on the same board (the Arduino Due) or takes the place of that firmware. It covers identifiers, file names, comments, strings, tests, docs and commit messages. Describe hardware generically (board, number of inputs and outputs), not by vendor variant names, and describe what OSC does rather than which software it resembles.
- `../private/` (beside this repo) is local only and does use those names. Never commit it, link to it from tracked files or paste its prose; when carrying text from it into a tracked file, remove the names.
- Never put requirement IDs from the local notes in anything checked in (code, comments, docs, commit messages). Describe the behaviour instead.
