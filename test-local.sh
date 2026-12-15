#!/usr/bin/env bash
# SPDX-License-Identifier: MPL-2.0
#
# Builds the firmware and plays it live in fm1-emu's fm1-live: the FM-1's screen and panel in a window, the
# computer keyboard as the keys, MIDI inputs, audio out.
#
#   ./test-local.sh                 build, then play
#   ./test-local.sh --no-build      play the last build
#   ./test-local.sh --fresh         start from blank flash (forget saved settings)
#   ./test-local.sh --mhz 160       anything else goes to fm1-live (see fm1-live --help)
#
# fm1-live is found from FM1_LIVE, then PATH, then the extracted release in .temp/work/. The emulated flash is
# kept in build/emu-flash.bin, so SAVE survives between runs.
set -euo pipefail
cd "$(dirname "$0")"

build=1
fresh=0
pass=()
for a in "$@"; do
    case "$a" in
        --no-build) build=0 ;;
        --fresh) fresh=1 ;;
        -h|--help) sed -n '3,13p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) pass+=("$a") ;;
    esac
done

live="${FM1_LIVE:-}"
if [ -z "$live" ]; then
    live="$(command -v fm1-live || true)"
fi
if [ -z "$live" ]; then
    live="$(ls .temp/work/fm1-emu-*/fm1-emu-*-linux-x86_64/fm1-live 2>/dev/null | sort -V | tail -n 1 || true)"
fi
if [ -z "$live" ] || [ ! -x "$live" ]; then
    echo "fm1-live not found: set FM1_LIVE, put it on PATH, or get it from github.com/joakimeriksson/fm1-emu/releases" >&2
    exit 1
fi

if [ "$build" = 1 ]; then
    if [ -z "${AC79_SDK:-}" ] && [ ! -d "$HOME/fw-AC79_AIoT_SDK" ] && [ -d .temp/reference/ac79-sdk ]; then
        export AC79_SDK="$PWD/.temp/reference/ac79-sdk"
    fi
    ./build.sh
fi

fwsc="app/build/loopcast.fwsc"
if [ ! -f "$fwsc" ]; then
    echo "$fwsc not found: run without --no-build" >&2
    exit 1
fi

mkdir -p build
flash="build/emu-flash.bin"
if [ "$fresh" = 1 ]; then
    rm -f "$flash"
fi

# WSL has no sound card: ALSA reaches WSLg's PulseAudio server only through the pulse plugin.
if grep -qi microsoft /proc/version 2>/dev/null && [ ! -f "$HOME/.asoundrc" ] && [ ! -f /etc/asound.conf ] \
        && ! ls /etc/alsa/conf.d/*pulse* >/dev/null 2>&1; then
    cat >&2 <<'EOF'
note: no ALSA route to WSLg's audio, so the emulator will play silently. To hear it:
    sudo apt install libasound2-plugins
    printf 'pcm.!default pulse\nctl.!default pulse\n' > ~/.asoundrc
EOF
fi

echo "playing $fwsc in $live"
exec "$live" --fwsc "$fwsc" --flash "$flash" ${pass[@]+"${pass[@]}"}
