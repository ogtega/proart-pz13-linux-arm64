# License scope

The root [MIT license](LICENSE) covers the project's documentation and original
repository tooling. It does **not** relicense the Linux kernel or third-party
material.

| Material | Terms |
| --- | --- |
| Project documentation, `containers/`, `scripts/`, `tests/`, and project userspace helpers | MIT |
| Kernel patches and added kernel drivers | Corresponding Linux source licensing; retain upstream notices and SPDX identifiers |
| PipeWire UCM probe patch under `userspace/` | LGPL-2.1-or-later, matching the modified PulseAudio-derived source files |
| Device-tree sources under `kernel/dts/` | BSD-3-Clause, as identified in their headers |
| Kernel configuration | Development configuration for the Linux kernel; no third-party firmware embedded |

The kernel's [COPYING](kernel/COPYING) is retained. The relevant
[GPL-2.0](LICENSES/GPL-2.0.txt) and [BSD-3-Clause](LICENSES/BSD-3-Clause.txt)
license references are included from the pinned kernel source. File-level
notices and upstream licensing take precedence over the project's MIT grant.
The [LGPL-2.1 text](LICENSES/LGPL-2.1.txt) is included for the PipeWire patch.

Firmware, OEM driver packages, calibration databases, Windows images, and game
assets are not distributed here. Their ownership and licenses are separate.
