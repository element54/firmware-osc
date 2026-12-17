# Getting started

From a fresh machine to a working setup for OSC: the tools, the clone with its submodule, the first build of the core on the host with its tests, and the simulator. Building and flashing the firmware of a board comes after that, in [building.md](building.md).

1. [What to install](#what-to-install)
2. [Clone the repository](#clone-the-repository) with its submodule.
3. [The first build and the tests](#the-first-build-and-the-tests) on the host.
4. [Run the simulator](#run-the-simulator).
5. [The handbook and the link check](#the-handbook-and-the-link-check).

[Where to read next](#where-to-read-next) points on to the rest of the developer docs.

## What to install

For the core, its tests and the simulator only Git, CMake and a C++ compiler are needed. The firmware of each board needs the tools of its port, which can wait until you build for a board.

| Tool | Version | Pinned in | Needed for |
| --- | --- | --- | --- |
| Git | any | | the clone and its submodule |
| CMake | 3.16 or newer | `host/CMakeLists.txt` | the host build |
| A C++17 compiler (GCC or Clang) | any recent | | the host build (warnings are errors) |
| ESP-IDF | 6.1 (CI: 6.1.1) | the `espressif/idf` image in `.github/workflows/ci.yml` | the ESP32 port |
| PlatformIO | 6.2.0 in CI | `.github/workflows/ci.yml` | the Raspberry Pi Pico 2 and Arduino Due ports |
| mdBook | 0.5.4 | `ci.yml`, `pages.yml` | the user handbook |
| lychee | 0.24.2 | `ci.yml`, `pages.yml` | the link check of the docs |
| git-cliff | 2.x | `cliff.toml` | the changelog, only for a release ([releasing.md](releasing.md)) |

The simulator runs on Unix only (Linux, macOS); the tests build anywhere CMake and a C++17 compiler do.

ESP-IDF is installed as Espressif describes it ([ESP-IDF](https://docs.espressif.com/projects/esp-idf/)); PlatformIO fetches the toolchains, platforms and Arduino cores itself on the first build. Both are covered in [building.md](building.md).

## Clone the repository

The OSRP specification and its test vectors are a Git submodule at `osrp/` ([core.md](core.md#the-osrp-specification)). Clone with it:

```sh
git clone --recurse-submodules https://github.com/element54/firmware-osc.git
cd firmware-osc
```

In a clone made without, fetch it with:

```sh
git submodule update --init
```

## The first build and the tests

From the repository root:

```sh
cmake -S host -B build/osc-host
cmake --build build/osc-host
ctest --test-dir build/osc-host --output-on-failure
```

This builds the core (`lib/osc-core/`), its tests `osc_tests` and the simulator `osc_sim` into `build/osc-host/`, and runs the tests against the test vectors. What they cover and how they work is in [testing.md](testing.md).

## Run the simulator

`osc_sim` runs the core on TCP with simulated pins, so a host such as SlotPilot can be tried without a board:

```sh
build/osc-host/osc_sim [port]     # OSRP on TCP, default port 7350
```

Its keys (a car passing a pin, the board's button, lines typed as on a serial link) and how to point a SlotPilot track profile at it are in the handbook: [Simulator osc_sim](../user/src/reference/simulator.md). How it is built is in [testing.md](testing.md#how-the-host-tests-and-the-simulator-are-built).

## The handbook and the link check

The user handbook is an mdBook in `docs/user/`. Build it and check the links of all docs, from the repository root:

```sh
mdbook build docs/user   # into docs/user/book/ (git-ignored)
lychee '*.md' 'docs/**/*.md' 'ports/*/*/README.md' 'docs/user/book/**/*.html'   # after mdbook build
```

lychee reads its options from `lychee.toml`: links between the files and their anchors only, offline. CI runs both ([testing.md](testing.md#what-ci-runs)).

## Where to read next

- [building.md](building.md): building and flashing each port's firmware.
- [testing.md](testing.md): the host tests, the test vectors and what CI runs.
- [layout.md](layout.md) and [core.md](core.md): where the code lives and how the core works; the [index](README.md) lists every area.
- [adding-a-port.md](adding-a-port.md): a new board or port.
- [releasing.md](releasing.md): how a version gets out.
