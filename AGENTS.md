# Working on this repository

Read `README.md`, `docs/development.md`, and `docs/status.md` first. The scope is
an experimental source package, not a device installer.

- Use `kernel/manifest.json` for the upstream commit and asset hashes. Apply only
  `kernel/patches/series`; numbered files under `patches/` are review references.
- Build in a fresh, case-sensitive Linux workspace using the documented public
  files. Do not rely on the ignored lab checkout, container images, firmware,
  old build outputs, or historical `tools/kbuild*.sh` scripts.
- Preserve a contributor's source edits and `.config` on incremental builds.
  Preparation is a one-time operation per workspace, not part of every build.
- Keep kernel/device-tree licensing and notices. New project tools/docs use MIT.
- Update manifest hashes when kernel assets change. Add intentional public files
  to both `.gitignore` and `PUBLIC_FILES.txt`.
- Run the Python tests and public-index checker from the README. For build
  changes, record toolchain, exact targets, exit status and output artifacts.
- A compiled kernel is not a boot-tested kernel. Do not claim hardware success
  from diagnostic modes, source checks, or an earlier binary's test results.
- Never publish raw lab dumps, credentials, firmware, or private initramfs data.
- Repository/build tasks do not authorize device reboots, partition writes,
  deployment, or changes to boot entries. Those need a separate user instruction.

There may be ignored local lab material in a maintainer's workspace. Treat it as
private historical evidence; the public build must work without it.
