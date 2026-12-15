#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Graham Coulby
# The manual's screenshots (app/docs/img), from the host simulator running app/tests/screens.txt, saved again
# with Pillow's lossless compression (the simulator's own PNGs are about twenty times bigger).
#   tools/shots.sh
set -e
cd "$(dirname "$0")/.."
./build.sh --host >/dev/null 2>&1 || { ./build.sh --host; exit 1; }
HOST="$(ls app/build/host/*_host | head -n 1)"
"$HOST" app/tests/screens.txt app/docs/img | grep -E "^(host|FAIL)"
rm -f app/docs/img/midi_out.txt
python3 - <<'PY'
import glob
from PIL import Image
for f in sorted(glob.glob("app/docs/img/*.png")):
    Image.open(f).convert("RGB").save(f, optimize=True)
PY
