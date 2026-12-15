# LOOPCAST

LOOPCAST is a firmware for the M-VAVE FM-1: a four-channel loop synth for printing melodic samples.

Try it in the browser, read the manual and install it at <https://gcoulby.github.io/loopcast-fm1/>.

## Build

Linux x86-64 (or WSL2 on Windows), with Python 3 and Pillow, a C compiler for the host simulator, and fm1-base's
pinned toolchain:

    git submodule update --init --recursive
    base/tools/setup_toolchain.sh --only jieli,ac79-sdk,uv,python
    ./build.sh                     # app/build/loopcast.fwsc
    ./build.sh --host              # the host simulator
    tests/run_tests.sh             # the engine core, then the app in the simulator
    ./test-local.sh                # play it in fm1-live (fm1-emu's window)

A release: `./build.sh --release X.Y` gives `app/build/loopcast-X.Y.fwsc`.

## Layout

| Path | What |
| --- | --- |
| `app/` | The app on fm1-base: input, screen, sound glue, saving (`app.h` is its contract with the platform) |
| `core/` | The engine core, plain C99 with no hardware, compiled for the FM-1 and natively for the tests |
| `base/` | fm1-base, a git submodule, with felucca-bsp in `base/bsp/` |
| `tests/` | `run_tests.sh`: the core natively against `golden.txt`, then every `app/tests/*.txt` in the host simulator |
| `tools/` | `host-cc`, `shots.sh` (the manual's screenshots), `site_theme.py` (the site's look) |
| `app/docs`, `app/site` | The manual and the site's front page |

## Site

`.github/workflows/pages.yml` builds the site on every push to main with fm1-base's tools (`base/tools/make_site.py`),
gives it the firmware's dark look and the manual a sidebar (`tools/site_theme.py`, colours in `app/site/theme.json`),
and deploys it to GitHub Pages; the repository's Pages source must be GitHub Actions. Its version comes from the
newest `vX.Y` tag: the tag itself on a tagged commit, else that version with `-devN`.

After a change to the screen, make the manual's screenshots again with `tools/shots.sh`.

## Install

[M-Flasher](https://jvitkauskas.github.io/m-apps/flasher/) (Windows, macOS, Linux) backs up the FM-1 and installs
the `.fwsc`; the site's Install page does it from Chrome or Edge. You install it at your own risk.

## Licence

MPL-2.0: see `LICENSING.md`. M-VAVE and FM-1 are trademarks of their owners; LOOPCAST is not affiliated with M-VAVE.
