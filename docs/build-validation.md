# Public build validation

**Passed on November 13, 2026:** a fresh upstream checkout plus only the public
source package produced the kernel Image, PZ13 DTB, and 1,289 loadable modules.
Configuration, compilation and staged module installation all exited zero.

## Reference environment

- Linux ARM64 container built from `containers/kernel-build.Dockerfile`.
- Ubuntu 24.04; GCC `13.3.0-6ubuntu2~24.04.1`; GNU Make 4.3.
- Docker on an Apple Silicon host, with a fresh case-sensitive named volume.
- Four parallel compilation jobs.
- Fresh shallow clone of `next-20261014`, verified at
  `d419d682257d813f6cb7a28e42b35d0edf4ad038`.
- Only the public repository files supplied as input. No lab source tree,
  cached kernel objects, firmware, or private initramfs used.

The commands follow [the build guide](development.md): check/apply the aggregate
patch, copy board sources and configuration, run `olddefconfig`, build `Image`,
`modules`, and `qcom/x1p42100-asus-proart-pz13.dtb`, then stage modules with
`INSTALL_MOD_STRIP=1`.

## Results

- Start/end: 20:17:25–20:28:40 UTC, about 11 minutes including the source clone.
- Kernel release: `7.3.0-rc7-next-20261014-pz13-dev-dirty`.
- No compiler warnings or errors appeared in the captured build log.
- `olddefconfig` only removed options made irrelevant by disabling embedded
  initramfs/firmware inputs; it did not add a private dependency.
- Artifact checksum verification passed; Image identifies as an ARM64 Linux
  boot executable. Module dependency metadata was generated, and a sampled
  module's vermagic matches the kernel release.
- Source tree used 2.1 GB; build output 3.2 GB; staged artifacts 138 MB.
- The DTB matches the saved p11 checksum exactly.

| Artifact | Bytes | SHA-256 |
| --- | ---: | --- |
| `Image` | 74705408 | `4c64dae75ea2d6b5ffeca14d68ba6864faea283d1add586afe7eefbb5551b2f4` |
| `x1p42100-asus-proart-pz13.dtb` | 219479 | `30bd09838ebd282b8e9088ccce53da33c2f9157c5ef09a0d2a9d79dfae31ca8c` |
| Resolved `config` | 327311 | `f1bee1047266179e48c95ae6c4388ad0333868f5a473b839103bea9346e7cc60` |

The input configuration and patch hashes are in
[`kernel/manifest.json`](../kernel/manifest.json). The local build log's SHA-256
is `c048893c605fd38280342418c5f5df27e9f89d77fd48c5b7734b35cf39e8f4f6`;
raw logs and binaries are intentionally outside the public file inventory.

## Scope

Compilation does not validate boot, suspend, device-tree schemas or userspace
integration. These outputs have not been installed on the tablet. Native x86
cross-compilation is documented but has not been exercised by this check.
Toolchain package updates and build timestamps can change artifact hashes; this
is a successful-build check, not a bit-for-bit reproducibility claim.
