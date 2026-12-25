# Linux on the ASUS ProArt PZ13

Experimental Linux bring-up for the **ASUS ProArt PZ13 HT5306QA**, with the
Qualcomm Snapdragon X Plus **X1P-42-100**. This repository contains kernel
changes, device-tree sources, a development configuration, and documented
hardware findings. It is independent of ASUS and Qualcomm.

**This is a development source release, not an installer or a supported kernel
distribution.** Suspend reliability is still under investigation. Firmware,
machine dumps, user data, and bootable binaries are not included.

## Current status

On **December 19, 2026**, a [combined test build](docs/build-validation.md#december-19-2026-combined-sleep-and-microphone-kernel)
completed two lid-triggered s2idle cycles on one boot. Deep residency,
Wi-Fi transfers and three-channel microphone capture were verified on
battery and after connecting the charger. Repeated boots and long-term
battery drain remain untested on this build.

An earlier suspend campaign finished on **October 22, 2026**. Image85 with
the p11 device tree completed six real sleep/wake cycles across three fresh
boots with Wake-on-Wi-Fi disabled. Power-button and touchpad wake were observed.
Wi-Fi wake remains unreliable, and a separate intermittent suspend-entry reset
has not been explained. See the [status and validation limits](docs/status.md).

A fresh public-source build booted on **November 14, 2026**, but an unattended
suspend attempt ended in an unexpected restart to the preserved fallback.
Revision 2 fixes missing Snap file capabilities and early Bluetooth firmware
loading in the local installation. Its test boot blocks sleep; it does not
establish suspend reliability or complete Ubuntu Snap compatibility.

| Area | Bring-up status |
| --- | --- |
| Display, touch, pen, keyboard | Working in recorded testing |
| GPU, speakers, Bluetooth, Wi-Fi | Working, with resume/recovery caveats |
| USB-C/DisplayPort and SD reader | Working in recorded testing; USB fixes included |
| Sensors and battery controls | Working with additional userspace integration |
| Cameras | Streaming demonstrated; tuning and autofocus work remain |
| Suspend | WoW-off configuration tested; broader reliability remains open |
| Hibernation | Not validated |

## Start here

- [Built-in speaker tuning with stock PipeWire](userspace/README.md#speaker-processing-on-stock-pipewire)
- [Build and development workflow](docs/development.md)
- [Build validation record](docs/build-validation.md)
- [Instructions for future agents](AGENTS.md)
- [Hardware status and known issues](docs/status.md)
- [Firmware and userspace requirements](docs/firmware.md)
- [Investigation history](docs/history.md)
- [Repository layout and private workspace](docs/repository-layout.md)
- [Contributing](CONTRIBUTING.md)
- [License scope](LICENSE.md)

The kernel source base is pinned to `next-20261014`, commit
`d419d682257d813f6cb7a28e42b35d0edf4ad038`. The aggregate patch in
[`kernel/patches/`](kernel/patches/series) is the application source of truth.
The numbered patches in [`patches/`](patches/README.md) are selected review
references; do not apply both sets.

The public configuration deliberately omits the original private initramfs and
embedded firmware. A new build is **not** the previously tested Image85 binary.
Keep a known-good boot entry and an independent recovery machine when testing.

## Build quick start

The public-source workflow was [validated on November 13, 2026](docs/build-validation.md)
in a fresh ARM64 Ubuntu container: kernel Image, PZ13 DTB, and 1,289 modules built
successfully without the private lab workspace.

You need internet access and at least 20 GB free space. From this repository's
root, with Docker installed and running:

```sh
docker build --platform linux/arm64 -t pz13-public-builder \
  -f containers/kernel-build.Dockerfile containers
docker volume create pz13-dev
docker run --rm -it --platform linux/arm64 \
  --mount type=bind,source="$PWD",target=/public,readonly \
  --mount type=volume,source=pz13-dev,target=/work \
  pz13-public-builder bash
```

Inside the container, set `repo_dir=/public` and `workspace=/work`, then follow
[steps 2–4 of the build guide](docs/development.md#2-prepare-once-in-a-new-workspace).
They fetch and verify the pinned kernel, apply the patch, compile, and collect
`Image`, the PZ13 DTB, modules, configuration and checksums. The guide also covers
native ARM64 Ubuntu, exporting Docker artifacts, and subsequent rebuilds.

The named volume keeps Linux sources on a case-sensitive filesystem, including
on macOS. Do not put the kernel checkout on a default macOS bind mount. A compiled
kernel still needs distribution-specific firmware, initramfs and boot integration;
see [firmware requirements](docs/firmware.md) before device testing.

## Repository checks

Python 3 and Git are sufficient for the repository checks; no tablet is needed:

```sh
python3 -m unittest discover -s tests -v
python3 scripts/check-public-tree.py
```

The second command inspects the **Git index**, including staged file contents.
It refuses files outside the explicit public inventory, gitlinks, symlinks,
binary payloads, and common credential patterns. It is a guard against accidental
publication, not a guarantee that arbitrary content is safe to disclose.
