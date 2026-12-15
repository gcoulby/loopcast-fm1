#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
# Copyright (C) 2026 Graham Coulby
"""Sets each factory scene's level trim so its loudest peak lands near the target, from tests/run_tests.sh's report.

    python3 tools/factory_trim.py [target]      # run from the repository root; rewrites tools/factory_trim.json
"""
import json
import os
import re
import subprocess
import sys

TARGET = float(sys.argv[1]) if len(sys.argv) > 1 else 0.75
PATH = "tools/factory_trim.json"


def regenerate():
    with open("core/factory_data.inc", "w") as f:
        subprocess.run(["python3", "tools/gen_factory.py"], stdout=f, check=True)


def peaks():
    out = subprocess.run(["tests/run_tests.sh"], capture_output=True, text=True).stdout
    return {m.group(1): float(m.group(2)) for m in re.finditer(r"scene (.+) peak ([0-9.]+)", out)}


trims = json.load(open(PATH)) if os.path.exists(PATH) else {}
for _ in range(3):
    regenerate()
    for name, pk in peaks().items():
        trims[name] = max(20, min(400, round(trims.get(name, 100) * TARGET / max(pk, 0.01))))
    json.dump(trims, open(PATH, "w"), indent=1, sort_keys=True)
regenerate()
print(json.dumps(trims))
