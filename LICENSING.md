# Licensing

**LOOPCAST is MPL-2.0** (full text in `LICENSE`). Every source file of this repository carries an
`SPDX-License-Identifier: MPL-2.0` header.

| Code | Where | Licence | Origin |
| --- | --- | --- | --- |
| The engine core | `core/` | MPL-2.0 | Written for this firmware |
| The app | `app/` | MPL-2.0 | Written for this firmware. Its layout and contract follow fm1-base's `template/` (MPL-2.0, Charles Vestal) |
| Tests and tools | `tests/`, `tools/`, `build.sh`, `test-local.sh` | MPL-2.0 | Written for this firmware |
| fm1-base | `base/` | MPL-2.0, file by file | [charlesvestal/fm1-base](https://github.com/charlesvestal/fm1-base), a git submodule pinned at commit `4860f8cd8ae671a8f69cccf279fbc1c2dc475680`. Its own `LICENSING.md` lists where its parts come from and the few that keep another licence |
| felucca-bsp | `base/bsp/` | MPL-2.0, file by file | [hugelton/felucca-bsp](https://github.com/hugelton/felucca-bsp), fm1-base's submodule: from Felucca by Leo Kuroshita (Hügelton Instruments), under MPL-2.0 with his permission (felucca-bsp#4) |

The firmware package also contains three files of the JieLi AC79 SDK (Apache-2.0), added by the build from the SDK
on the build machine; they are not in this repository.

No code is copied from Felucca itself (GPL-3.0).
