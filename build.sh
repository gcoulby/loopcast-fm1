#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Graham Coulby
# Build LOOPCAST with fm1-base (base/).
#   ./build.sh                  app/build/loopcast.fwsc (dev package)
#   ./build.sh --host           the host simulator: app/build/host/loopcast_host
#   ./build.sh --web            the browser emulator: app/build/emu/ (needs Emscripten's emcc)
#   ./build.sh --release X.Y    a release package: app/build/loopcast-X.Y.fwsc
#   JIELI_TOOLCHAIN  JieLi Linux toolchain (default: ~/.jieli/toolchain, or base/.toolchain from setup_toolchain.sh)
#   AC79_SDK         JieLi AC79 SDK, or a folder holding the three files the package needs
#                    (cpu/wl82/tools/uboot.boot, cfg_tool.bin, cfg/eq_cfg_hw.bin)
#   CC               host compiler for --host (default: tools/host-cc)
set -e
cd "$(dirname "$0")"
if [ -z "${JIELI_TOOLCHAIN:-}" ] && [ -d base/.toolchain/jieli/toolchain ]; then
    export JIELI_TOOLCHAIN="$PWD/base/.toolchain/jieli/toolchain"
fi
if [ -z "${AC79_SDK:-}" ] && [ -d base/.toolchain/ac79-sdk ]; then
    export AC79_SDK="$PWD/base/.toolchain/ac79-sdk"
fi
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
export CC="${CC:-$(pwd)/tools/host-cc}"
[ -f base/tools/build.py ] || { echo "build.sh: no fm1-base in base/ (git submodule update --init --recursive)"; exit 1; }
PY=python3
[ -x base/.venv/bin/python ] && PY=base/.venv/bin/python
exec "$PY" base/tools/build.py app "$@"
