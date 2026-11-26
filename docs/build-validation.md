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

## November 14 native ARM64 build and installation

A fresh checkout of the same pinned commit was built on the development tablet
using Ubuntu 26.04, GCC `15.2.0-16ubuntu1`, GNU ld 2.46, and four build jobs.
Only the public patch series and device-tree sources were applied. The local
configuration used a unique release suffix and an empty built-in command line
so GRUB could supply root-filesystem arguments and a separately generated
initramfs. Firmware was used only during local installation, not compilation.

`olddefconfig`, `Image modules qcom/x1p42100-asus-proart-pz13.dtb`, and staged
`modules_install` with `INSTALL_MOD_STRIP=1` all exited zero. The first build,
`7.3.0-rc7-next-20261014-pz13-sanity-20261114-dirty`, produced 1,289 modules and
booted successfully. It subsequently failed to return from an unattended
suspend attempt; see [the incident and its limits](status.md#november-14-public-source-boot-check).

A second, incremental build preserves that workspace and enables
`CONFIG_SQUASHFS_XATTR` to address missing Snap file capabilities. All the same
targets exited zero, with 1,289 modules and matching sampled module version
metadata. Its release is
`7.3.0-rc7-next-20261014-pz13-sanity2-20261114-dirty`.

| Revision 2 artifact | SHA-256 |
| --- | --- |
| Image | `ab85ccb847c7b794be7194f0bf6111f2bba039b777e18d8653b566842979a5a4` |
| PZ13 DTB | `30bd09838ebd282b8e9088ccce53da33c2f9157c5ef09a0d2a9d79dfae31ca8c` |
| Resolved config | `c09f1691457cc1dd1625d6713a18a49a7d5b5ada1c971c29baeabfe8435e5417` |

Revision 2 is installed in a separate local EFI entry with matching modules
and an initramfs that explicitly includes the board's Bluetooth firmware.
Installed artifact checksums and GRUB filesystem reads were checked. The
existing Image74 and Image85 kernels and device trees were preserved. This
revision booted successfully on November 14. Runtime checks confirmed readable
Snap file capabilities and successful early Bluetooth firmware loading. The
prompting client still lacks a required AppArmor notification interface. Its
test entry temporarily blocks systemd sleep operations and prevented a later
idle suspend attempt; that is an investigation safeguard, not a suspend fix.
A transient sleep inhibitor was subsequently added because the mask alone
still allowed sleep-preparation notifications to interrupt Wi-Fi briefly.

## November 14 recovery-workqueue correction

Revision 3 removes `WQ_MEM_RECLAIM` from the freezable ath12k reset queue after
a runtime warning showed it flushing a non-reclaim MHI queue. Ordering and
the suspend freeze behavior remain. This corrects the workqueue dependency
contract; it does not establish the cause of the firmware recovery itself.

The revised aggregate applied successfully to fresh copies of all 36 affected
files from the pinned upstream commit. Every resulting file matched the
incremental build workspace. Its configuration was preserved, changing only
the local release suffix to `-pz13-sanity3-20261114`.

Using the same native GCC `15.2.0-16ubuntu1` and GNU ld 2.46, `olddefconfig`,
`ARCH=arm64 -j4 Image modules qcom/x1p42100-asus-proart-pz13.dtb`, and staged
`modules_install INSTALL_MOD_STRIP=1` all exited zero. There were no compiler
warnings. The build produced 1,289 modules with matching sampled version
metadata and release `7.3.0-rc7-next-20261014-pz13-sanity3-20261114-dirty`.

| Revision 3 artifact | SHA-256 |
| --- | --- |
| Image | `a0ed1603392bcee547c22570ac3d10b0790807e05f59a71f0da66b8b33c83826` |
| PZ13 DTB | `30bd09838ebd282b8e9088ccce53da33c2f9157c5ef09a0d2a9d79dfae31ca8c` |
| Resolved config | `ac45dd7802f3b8f94646d6e9acb9d63339689e485e92ceda2f0d5925f18e5f3b` |

Revision 3 booted successfully on November 14 at 04:41 UTC. Its separate test
entry uses quieter console logging, masks sleep, and starts a sleep inhibitor
to prevent the earlier NetworkManager sleep-preparation interruptions.
Installed checksums, required initramfs firmware, and GRUB filesystem reads
passed validation. Runtime checks confirmed the sleep inhibitor active,
Bluetooth firmware loading successfully, and normal Wi-Fi selection falling
back to 5 GHz after a 6 GHz authentication timeout. The temporary frequency
restriction from revision 2 was not carried into this boot. Firmware recovery
and suspend remain unvalidated on revision 3. Earlier boot artifacts remain
unchanged, and Image74 remains the persistent default after this one-time boot.
