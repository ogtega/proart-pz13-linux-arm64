# Building the development sources

This guide builds an ARM64 **kernel Image, loadable modules, and PZ13 DTB**.
It does not install Linux, build an initramfs, install firmware, or change any
boot entry. Those are separate integration steps in [firmware](firmware.md).

Use a case-sensitive Linux filesystem. On macOS, use the Docker named-volume
route below: bind-mounting a default macOS filesystem as the kernel work tree
can corrupt case-distinct source names. Budget at least 20 GB free space for the
checkout, build and artifacts, and start with four build jobs on an 8 GB VM.
Source download requires internet access. Full-build timing depends on the host.

## 1. Choose a build environment

### Native ARM64 Ubuntu 24.04

From a clone of this repository:

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  bc bison build-essential ca-certificates cpio file flex git kmod \
  libelf-dev libssl-dev pkg-config python3 rsync xz-utils
repo_dir="$PWD"
workspace="$repo_dir/work"
mkdir -p "$workspace"
```

The public configuration does not enable Rust or BTF; neither a Rust toolchain
nor pahole is needed for this configuration. Recheck the pinned kernel's
`Documentation/process/changes.rst` if you enable additional features.

### macOS or another Docker host

From this repository root, build the supplied toolchain and open a Linux shell:

```sh
docker build --platform linux/arm64 -t pz13-public-builder \
  -f containers/kernel-build.Dockerfile containers
docker volume create pz13-dev
docker run --rm -it --platform linux/arm64 \
  --mount type=bind,source="$PWD",target=/public,readonly \
  --mount type=volume,source=pz13-dev,target=/work \
  pz13-public-builder bash
```

Inside that shell, set:

```sh
repo_dir=/public
workspace=/work
```

Run the remaining preparation/build commands **inside this Linux shell**.
The source and output stay in the named volume after the shell exits. The public
repository is mounted read-only. On an x86 host this ARM64 container uses
emulation and can be slow; native x86 Linux cross-compilation is described below.
The Dockerfile records the OS/package setup, but package repositories can change;
it is not a promise of bit-identical toolchain binaries over time.

## 2. Prepare once in a new workspace

The following shell block stops at the first error and refuses to overwrite an
existing source tree or build configuration. Do not rerun it for incremental
builds. Use another workspace/volume for an independent clean build.

```sh
(
  set -eu
  test ! -e "$workspace/linux"
  test ! -e "$workspace/output"
  git clone --depth 1 --branch next-20261014 --single-branch \
    https://git.kernel.org/pub/scm/linux/kernel/git/next/linux-next.git \
    "$workspace/linux"
  test "$(git -C "$workspace/linux" rev-parse HEAD)" = \
    d419d682257d813f6cb7a28e42b35d0edf4ad038
  git -C "$workspace/linux" apply --check \
    "$repo_dir/kernel/patches/pz13-next-20261014.patch"
  git -C "$workspace/linux" apply \
    "$repo_dir/kernel/patches/pz13-next-20261014.patch"
  cp "$repo_dir"/kernel/dts/* "$workspace/linux/arch/arm64/boot/dts/qcom/"
  mkdir -p "$workspace/output"
  cp "$repo_dir/kernel/config.pz13" "$workspace/output/.config"
)
```

Only continue if this exits successfully. A failed clone leaves a partial
workspace to inspect; the instructions never delete it automatically.
Use only the aggregate. It includes review patches through 41,
[quieter speaker power transitions](build-validation.md#speaker-startup-and-console-logging)
and [reference 74 for the speaker compander port](build-validation.md#speaker-compander-transport).
It also includes [PZ13 speaker suspend preparation](build-validation.md#pz13-speaker-suspend-preparation).
The machine driver asks idle speaker devices to suspend before system
sleep. An application holding the PCM must still release it for this to work.
Routine SoundWire clock-stop and WSA884x runtime messages use dynamic
debug. Enabling them with a retained boot console can change timing.
[References 42–73](../patches/README.md) cover SoundWire, amplifier
and feedback experiments. They are for review only. Reference 50
targets a separate AudioReach topology repository.
The shallow tag avoids downloading the entire
linux-next history; the commit comparison verifies the annotated tag's target.

## 3. Compile

```sh
make -C "$workspace/linux" O="$workspace/output" ARCH=arm64 olddefconfig
make -C "$workspace/linux" O="$workspace/output" ARCH=arm64 -j4 \
  Image modules qcom/x1p42100-asus-proart-pz13.dtb
```

Both commands must exit zero. `olddefconfig` adapts the saved configuration to
the installed compiler; it must not request private initramfs or firmware files.
This public configuration embeds neither.

For **native x86 Linux cross-compilation**, additionally install
`gcc-aarch64-linux-gnu binutils-aarch64-linux-gnu` and add
`CROSS_COMPILE=aarch64-linux-gnu-` to every `make` command in this guide, including
`olddefconfig`, `modules_install`, and `kernelrelease`. The reference validation
uses native ARM64; cross-compilation is an alternate, separately unvalidated path.

## 4. Collect and verify outputs

After the compile succeeds:

```sh
(
  set -eu
  mkdir -p "$workspace/artifacts"
  make -C "$workspace/linux" O="$workspace/output" ARCH=arm64 \
    INSTALL_MOD_PATH="$workspace/artifacts/modules" INSTALL_MOD_STRIP=1 modules_install
  cp "$workspace/output/arch/arm64/boot/Image" "$workspace/artifacts/Image"
  cp "$workspace/output/arch/arm64/boot/dts/qcom/x1p42100-asus-proart-pz13.dtb" \
    "$workspace/artifacts/"
  cp "$workspace/output/.config" "$workspace/artifacts/config"
  make -s -C "$workspace/linux" O="$workspace/output" ARCH=arm64 kernelrelease \
    > "$workspace/artifacts/kernelrelease"
  cd "$workspace/artifacts"
  sha256sum Image x1p42100-asus-proart-pz13.dtb config > SHA256SUMS
  cat kernelrelease
  sha256sum -c SHA256SUMS
  find modules -name '*.ko' | wc -l
)
```

This installs modules only into the staging directory, **not the host OS**.
Expect a nonempty Image, DTB, resolved config, and modules under
`artifacts/modules/lib/modules/<kernelrelease>/`. The exact release is recorded
in `kernelrelease`; do not infer it from an old image number. The module `build`
symlink refers to this build workspace; this is not a portable headers package.
The release can end in `-dirty` because the public patches modify the upstream
Git checkout. That suffix alone does not indicate a failed build.

To export artifacts from the Docker volume, exit its shell and run on the host:

```sh
docker run --rm --platform linux/arm64 \
  --mount type=volume,source=pz13-dev,target=/work,readonly \
  pz13-public-builder tar -C /work/artifacts -czf - . > pz13-build-artifacts.tar.gz
```

The archive is ignored by Git. It is a development artifact, not an installer.

## 5. Iterate without discarding edits

Reopen the same Docker volume (or native shell) and set `repo_dir`/`workspace`
as above. Edit the prepared source under `$workspace/linux`, then rerun step 3.
Keep the existing output directory for incremental compilation. Do not recopy
`kernel/config.pz13` over a modified `.config` or reapply the aggregate patch.
Recollect artifacts after a successful rebuild. Use `make ... menuconfig` only
with the optional `libncurses-dev` dependency installed.

For contributions, move reviewed changes back into the public patch/source assets,
update their manifest hashes, and run the [repository checks](../README.md#repository-checks).
Changes made only inside the Docker volume are not automatically saved to this repo.

## Source provenance and boot limits

`kernel/manifest.json` pins the base and hashes exported kernel assets. The
aggregate reproduces 36 selected device-related working-tree files; unrelated
netfilter/litmus differences in the old lab checkout were excluded. It includes
ADSP and disabled-by-default SMP2P helper drivers.

The board source is saved p10 with a relative camera include. The p11 clocks
are in the aggregate `hamoa.dtsi` diff. Packaging checks compiled this board to
the saved p11 DTB SHA-256
`30bd09838ebd282b8e9088ccce53da33c2f9157c5ef09a0d2a9d79dfae31ca8c`.
That does not establish schema conformance; the eleven-clock binding still needs
cleanup. See [build validation](build-validation.md) for the actual build result.

The public configuration is derived from Image85 with a `-pz13-dev` suffix and
without its private initramfs or embedded firmware. It retains a forced
bring-up command line: review `CONFIG_CMDLINE*`, your bootloader's DT-loading
behavior, matching modules and your distribution's initramfs before any boot.
A newly compiled artifact is not the previously hardware-tested Image85 binary.

Keep a verified working boot entry and external recovery access. Save user
applications before tests. The hardware workflow used s2idle and `pm_async=0`;
do not select deep sleep or stop the ADSP as an exploratory shortcut. Compilation
here neither deploys nor validates a running system.
