# Releasing

How a version of OSC gets out: the version number, the changelog, the tag, what the release workflow does after it, the release files and the handbook online.

Most of it is automated:

1. A person sets the version in `VERSION`, regenerates the changelog, commits both and pushes a tag `v<version>`.
2. GitHub Actions builds and tests every board, publishes the release with the files to flash and the changelog's section as its notes, and puts the version's handbook on GitHub Pages.

The pieces live in `VERSION`, `cliff.toml` and `CHANGELOG.md`, `tools/release-notes.sh` and `tools/pages.sh`, and the workflows `.github/workflows/release.yml`, `ci.yml` and `pages.yml`.

<!-- TODO(step3): this page describes the changelog, the release notes and the Pages workflow as committed on main up to acba4cb (step 3 of the docs plan); check it again once step 3 is finished. -->

## Version numbers

Versions follow [SemVer 2.0.0](https://semver.org/spec/v2.0.0.html) and are set only in the file `VERSION` at the root. It is read by:

- `ports/espressif/esp32/CMakeLists.txt`, as `PROJECT_VER`;
- `ports/version.py`, a pre script of both PlatformIO ports, as `OSC_VERSION`;
- `host/CMakeLists.txt` for the simulator, which appends `-sim`.

The firmware reports it as `fw=` in `HELLO`, and the image mark carries it ([update.md](update.md#the-image-mark)). Before 1.0.0 a breaking change raises MINOR. Commit messages follow [Conventional Commits 1.0.0](https://www.conventionalcommits.org/en/v1.0.0/); their types decide the next version (`feat` MINOR, `fix` PATCH, a breaking change MAJOR, or MINOR before 1.0.0).

## The changelog

`CHANGELOG.md` is generated from the commit messages with [git-cliff](https://git-cliff.org) 2.x and `cliff.toml`, in the [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) format; it is never edited by hand. Only `feat`, `fix`, `perf` and breaking changes are listed. The first release gets the summary written in `cliff.toml` instead of its commits.

```sh
git-cliff -o CHANGELOG.md                  # regenerate it from the commits
git-cliff --tag vX.Y.Z -o CHANGELOG.md     # before tagging: the new commits under that version
tools/release-notes.sh X.Y.Z               # the version's section, as the release publishes it
```

## Tagging

1. Set the version in `VERSION`.
2. Run `git-cliff --tag v<version> -o CHANGELOG.md`.
3. Commit both, tag the commit `v<version>` and push the tag.

Nothing else publishes. A tag with a `-` (e.g. `v0.2.0-rc.1`) makes a pre-release.

## What the release workflow does

`.github/workflows/release.yml` runs on a pushed tag `v*`:

| Job | What it does |
| --- | --- |
| `version` | Checks that `VERSION` holds a SemVer version and that the tag is `v` + `VERSION`, and that `CHANGELOG.md` has a section for it (a dry run only warns). |
| `build` | Calls `ci.yml`: the host tests, the handbook and every board's firmware ([testing.md](testing.md#what-ci-runs)); everything must pass. |
| `files` | Takes CI's artifacts (`osc-*`) and names the files to flash after version and board, adds `THIRD-PARTY.md`, `osc-<version>-licenses.zip` (`THIRD-PARTY.md`, `LICENSE`, `licenses/`) and `SHA256SUMS`, and keeps them as the artifact `release`. |
| `publish` | Only for a pushed tag, and the only job allowed to write: creates the GitHub release with those files, titled `OSC <version>`, with the version's section of `CHANGELOG.md` (`tools/release-notes.sh`) as its notes. |
| `pages` | Calls `pages.yml` for the version's handbook, once the release is out. |

Run by hand (`workflow_dispatch`), it is a dry run: everything but `publish` (and so `pages`), with the files kept as the artifact `release` to look at. An artifact name in `ci.yml` and a file the release takes change in both workflows together.

## The release files

Each release has the firmware of every board, named `osc-<version>-<board>…` with the board as the controller reports it (`board=` in `HELLO`):

- ESP32 (`esp32c3`, `esp32s3`, `esp32-s3-8di-8ro`): `-full.bin` (merged for offset 0), `-update.bin` (the app, for an update over OSRP) and `-parts.zip` (the pieces with `flash_args`).
- Arduino Due: `arduino-due.bin` and `arduino-due-update.bin` (the build `due_update`).
- Raspberry Pi Pico 2 and Pico 2 W (`pico2`, `pico2w`): `-install.uf2`, `-update.bin` and `.uf2`.

What each file is for, from the user's side, is in the handbook: [Release files](../user/src/reference/release-files.md). Where the files come from in each build is in [building.md](building.md).

`THIRD-PARTY.md` lists the code of others in each image (checked against ESP-IDF 6.1.1, the pinned components, the Arduino SAM core 1.6.12 and Arduino-Pico 6.0.0), with the texts in `licenses/`. Check it again when one of those versions changes or a port links another part of its SDK.

## The handbook online

`.github/workflows/pages.yml` publishes the user handbook on GitHub Pages, https://element54.github.io/firmware-osc/, from the branch `gh-pages`, through `tools/pages.sh`:

- every push to `main` as `dev/`, with a notice on every page that it is the development version;
- every release, called by `release.yml` after publishing, as `v<major>.<minor>/` (a patch release replaces it) and, unless it is a pre-release, `latest/`, which never goes back to an older version.

The root leads to `latest/`, or to `dev/` while there is no release. `tools/pages.sh build dev <out-dir>` builds the same folders by hand. Until the first release the README links the handbook's `dev/`; with the first release that link switches to `latest/`.
