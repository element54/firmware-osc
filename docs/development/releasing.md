# Releasing

How a version of OSC gets out: the version number, the changelog, the tag, what the release workflow does after it, the release files and the handbook online.

Most of it is automated:

1. A person sets the version in `VERSION`, regenerates the changelog, commits both and pushes a tag `v<version>`.
2. GitHub Actions builds and tests every board, publishes the release with the files to flash and the changelog's section as its notes, and puts the version's handbook on GitHub Pages.

The pieces:

- `VERSION`;
- `cliff.toml` and `CHANGELOG.md`;
- `tools/release-notes.sh` and `tools/pages.sh`;
- the workflows `.github/workflows/release.yml`, `ci.yml` and `pages.yml`.

## Version numbers

Versions follow [SemVer 2.0.0](https://semver.org/spec/v2.0.0.html) and are set only in the file `VERSION` at the root. It is read by:

- `ports/espressif/esp32/CMakeLists.txt`, as `PROJECT_VER`;
- `ports/version.py`, a pre script of both PlatformIO ports, as `OSC_VERSION`;
- `host/CMakeLists.txt` for the simulator, which appends `-sim`.

The firmware reports it as `fw=` in `HELLO`, and the image mark carries it ([update.md](update.md#the-image-mark)).

- Before 1.0.0 a breaking change raises MINOR.
- Commit messages follow [Conventional Commits 1.0.0](https://www.conventionalcommits.org/en/v1.0.0/); their types decide the next version: `feat` MINOR, `fix` PATCH, a breaking change MAJOR (MINOR before 1.0.0).

## The changelog

`CHANGELOG.md` is generated from the commit messages with [git-cliff](https://git-cliff.org) and never edited by hand. git-cliff 2.x, `cliff.toml`:

- Keep a Changelog groups from the Conventional Commits;
- only `feat`, `fix`, `perf` and breaking changes are listed;
- the first release gets the summary written in `cliff.toml` instead of its commits, a placeholder until it is rewritten before that release ([below](#the-first-release)).

```sh
git-cliff -o CHANGELOG.md                  # regenerate it from the commits
git-cliff --tag vX.Y.Z -o CHANGELOG.md     # before tagging: the new commits under that version
tools/release-notes.sh X.Y.Z               # the version's section, as the release publishes it
```

A version whose commits are all of other types (`docs`, `ci`, `chore`, …) gets an empty section, and the release fails on it (`tools/release-notes.sh` finds no notes): such changes go out with the next `feat`, `fix` or `perf`.

## Tagging

Releases:

1. Set `VERSION`.
2. Run `git-cliff --tag v<version> -o CHANGELOG.md`.
3. Commit both.
4. Tag `v<version>` on that commit and push the tag; nothing else publishes.

A tag with a `-` (e.g. `v0.2.0-rc.1`) makes a pre-release.

Also before a release:

- **The README's handbook link:** until the first release the README links the handbook's `dev/`; with the first release switch that link to https://element54.github.io/firmware-osc/latest/.
- **`THIRD-PARTY.md`** lists the code of others in each image (checked against ESP-IDF 6.1.1, the pinned components, the Arduino SAM core 1.6.12 and Arduino-Pico 6.0.0), with the texts in `licenses/`. Check it again when one of those versions changes or a port links another part of its SDK.

### The first release

The first release, `v0.1.0` (the version `VERSION` holds now), differs:

1. Rewrite the summary of the first release in `cliff.toml` (marked PLACEHOLDER) before tagging; it stands in the changelog instead of the commits.
2. Run `git-cliff --tag v0.1.0 -o CHANGELOG.md` and commit it with the summary.
3. Switch the README's handbook link from `dev/` to `latest/` (https://element54.github.io/firmware-osc/latest/).
4. GitHub Pages must be switched on once in the repository's settings (Pages: deploy from the branch `gh-pages`, folder `/`), after the first push to `main` has made that branch.

## What the release workflow does

`.github/workflows/release.yml` runs on a pushed tag `v*`.

| Job | What it does |
| --- | --- |
| `version` | Checks the tag is `v` + `VERSION` (SemVer). Fails early when the version's section of `CHANGELOG.md` is missing; a dry run only warns. |
| `build` | Calls `ci.yml`; everything must pass. |
| `files` | Downloads its artifacts (`osc-*`, the same run) and names the files to flash `osc-<version>-<board>…` ([The release files](#the-release-files)); adds `THIRD-PARTY.md`, `osc-<version>-licenses.zip` (`THIRD-PARTY.md`, `LICENSE`, `licenses/`) and `SHA256SUMS`; keeps them as the artifact `release`. |
| `publish` | Only for a pushed tag, and the only job with `contents: write`. Makes the GitHub release with `gh release create`: the notes are the version's section of `CHANGELOG.md`, cut by `tools/release-notes.sh`; a prerelease when the tag has a `-`. |
| `pages` | Then calls `pages.yml` for the version's handbook ([below](#the-handbook-online)). |

- Run by hand (`workflow_dispatch`) it is a dry run: everything but `publish`.
- An artifact name in `ci.yml` or a file the release takes changes in both workflows together.

## The release files

Each release has the firmware of every board, named `osc-<version>-<board>…` with the board as the controller reports it (`board=` in `HELLO`):

| Board | Files |
| --- | --- |
| ESP32 (`esp32c3`, `esp32s3`, `esp32-s3-8di-8ro`) | `-full.bin` (merged for offset 0), `-update.bin` (the app, for an update over OSRP) and `-parts.zip` (the pieces with `flash_args`). |
| Arduino Due | `arduino-due.bin` and `arduino-due-update.bin` (the build `due_update`). |
| Raspberry Pi Pico 2 and Pico 2 W (`pico2`, `pico2w`) | `-install.uf2`, `-update.bin` and `.uf2`. |

What each file is for, from the user's side, is in the handbook: [Release files](../user/src/reference/release-files.md). Where the files come from in each build is in [building.md](building.md).

## The handbook online

`.github/workflows/pages.yml` publishes the handbook on GitHub Pages (https://element54.github.io/firmware-osc/, branch `gh-pages`, one commit pushed with `--force-with-lease`) through `tools/pages.sh`:

| Folder | When |
| --- | --- |
| `dev/` | Every push to `main`, with the notice of the development version (`docs/user/online/dev-notice.js`). |
| `vX.Y/` | Every release, called by `release.yml` after publishing. |
| `latest/` | Every release unless it is a pre-release; it never goes back to an older version. |
| the root | Leads to `latest/`, or to `dev/` while there is no release. |

`tools/pages.sh build dev <out-dir>` builds the same folders by hand.
