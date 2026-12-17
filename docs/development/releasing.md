# Releasing

How a version of OSC gets out: the version number, the changelog, the tag, what the release workflow does after it, the release files and the handbook online.

Most of it is automated:

1. A person sets the version in `VERSION`, regenerates the changelog, commits both and pushes a tag `v<version>`.
2. GitHub Actions builds and tests every board, publishes the release with the files to flash and the changelog's section as its notes, and puts the version's handbook on GitHub Pages.

The pieces live in `VERSION`, `cliff.toml` and `CHANGELOG.md`, `tools/release-notes.sh` and `tools/pages.sh`, and the workflows `.github/workflows/release.yml`, `ci.yml` and `pages.yml`.

## Version numbers

Versions follow [SemVer 2.0.0](https://semver.org/spec/v2.0.0.html) and are set only in the file `VERSION` at the root. It is read by:

- `ports/espressif/esp32/CMakeLists.txt`, as `PROJECT_VER`;
- `ports/version.py`, a pre script of both PlatformIO ports, as `OSC_VERSION`;
- `host/CMakeLists.txt` for the simulator, which appends `-sim`.

The firmware reports it as `fw=` in `HELLO`, and the image mark carries it ([update.md](update.md#the-image-mark)). Before 1.0.0 a breaking change raises MINOR. Commit messages follow [Conventional Commits 1.0.0](https://www.conventionalcommits.org/en/v1.0.0/); their types decide the next version (`feat` MINOR, `fix` PATCH, a breaking change MAJOR, or MINOR before 1.0.0).

## The changelog

`CHANGELOG.md` is generated from the commit messages with [git-cliff](https://git-cliff.org) and never edited by hand (git-cliff 2.x, `cliff.toml`: Keep a Changelog groups from the Conventional Commits; only `feat`, `fix`, `perf` and breaking changes are listed; the first release gets the summary written in `cliff.toml` instead of its commits, a placeholder until it is rewritten before that release).

```sh
git-cliff -o CHANGELOG.md                  # regenerate it from the commits
git-cliff --tag vX.Y.Z -o CHANGELOG.md     # before tagging: the new commits under that version
tools/release-notes.sh X.Y.Z               # the version's section, as the release publishes it
```

A version whose commits are all of other types (`docs`, `ci`, `chore`, …) gets an empty section, and the release fails on it (`tools/release-notes.sh` finds no notes): such changes go out with the next `feat`, `fix` or `perf`.

## Tagging

Releases: set `VERSION`, run `git-cliff --tag v<version> -o CHANGELOG.md`, commit both, tag `v<version>` on that commit and push the tag; nothing else publishes. Until the first release the README links the handbook's `dev/`; with the first release switch that link to https://element54.github.io/firmware-osc/latest/. `THIRD-PARTY.md` lists the code of others in each image (checked against ESP-IDF 6.1.1, the pinned components, the Arduino SAM core 1.6.12 and Arduino-Pico 6.0.0) with the texts in `licenses/`: check it again when one of those versions changes or a port links another part of its SDK.

A tag with a `-` (e.g. `v0.2.0-rc.1`) makes a pre-release.

### The first release

The first release, `v0.1.0` (the version `VERSION` holds now), differs:

1. Rewrite the summary of the first release in `cliff.toml` (marked PLACEHOLDER) before tagging; it stands in the changelog instead of the commits.
2. Run `git-cliff --tag v0.1.0 -o CHANGELOG.md` and commit it with the summary.
3. Switch the README's handbook link from `dev/` to `latest/` (https://element54.github.io/firmware-osc/latest/).
4. GitHub Pages must be switched on once in the repository's settings (Pages: deploy from the branch `gh-pages`, folder `/`), after the first push to `main` has made that branch.

## What the release workflow does

`.github/workflows/release.yml` runs on a pushed tag `v*`: job `version` checks the tag is `v` + `VERSION` (SemVer), job `build` calls `ci.yml` (everything must pass), job `files` downloads its artifacts (`osc-*`, the same run) and names the files to flash `osc-<version>-<board>…` with the board as in `board=` (ESP32 `-full.bin` merged for offset 0, `-update.bin` the app, `-parts.zip` the pieces with `flash_args`; Due `arduino-due.bin`, `arduino-due-update.bin`; Pico `-install.uf2`, `-update.bin`, `.uf2`), adds `THIRD-PARTY.md`, `osc-<version>-licenses.zip` (`THIRD-PARTY.md`, `LICENSE`, `licenses/`) and `SHA256SUMS`, and keeps them as the artifact `release`; job `publish`, only for a pushed tag and the only job with `contents: write`, makes the GitHub release with `gh release create` (the notes are the version's section of `CHANGELOG.md`, cut by `tools/release-notes.sh`; job `version` fails early when the section is missing, a dry run only warns; a prerelease when the tag has a `-`); job `pages` then calls `pages.yml` for the version's handbook. Run by hand (`workflow_dispatch`) it is a dry run: everything but `publish`. An artifact name in `ci.yml` or a file the release takes changes in both workflows together.

The release files and what each is for are [below](#the-release-files).

## The release files

Each release has the firmware of every board, named `osc-<version>-<board>…` with the board as the controller reports it (`board=` in `HELLO`):

- ESP32 (`esp32c3`, `esp32s3`, `esp32-s3-8di-8ro`): `-full.bin` (merged for offset 0), `-update.bin` (the app, for an update over OSRP) and `-parts.zip` (the pieces with `flash_args`).
- Arduino Due: `arduino-due.bin` and `arduino-due-update.bin` (the build `due_update`).
- Raspberry Pi Pico 2 and Pico 2 W (`pico2`, `pico2w`): `-install.uf2`, `-update.bin` and `.uf2`.

What each file is for, from the user's side, is in the handbook: [Release files](../user/src/reference/release-files.md). Where the files come from in each build is in [building.md](building.md).

## The handbook online

`.github/workflows/pages.yml` publishes the handbook on GitHub Pages (https://element54.github.io/firmware-osc/, branch `gh-pages`, one commit pushed with `--force-with-lease`) through `tools/pages.sh`: every push to `main` as `dev/` (with the notice of the development version, `docs/user/online/dev-notice.js`), every release, called by `release.yml` after publishing, as `vX.Y/` and, unless it is a pre-release, `latest/`, which never goes back to an older version; the root leads to `latest/`, or to `dev/` while there is no release.

`tools/pages.sh build dev <out-dir>` builds the same folders by hand.
