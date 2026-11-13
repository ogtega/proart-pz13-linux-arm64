# Repository layout

| Path | Purpose |
| --- | --- |
| `kernel/` | Pinned base, aggregate source patch, portable board sources and development configuration |
| `patches/` | Selected numbered review references, not another application series |
| `userspace/` | CDSP startup component and integration notes |
| `docs/` | Curated public status, history and workflow |
| `containers/` | Ubuntu ARM64 build environment |
| `AGENTS.md` | Build and contribution instructions for future agents |
| `scripts/`, `tests/` | Public-index checks and their tests |
| `PUBLIC_FILES.txt` | Exact intended public file inventory |

## Existing development workspace

The original workspace is retained in place so old experiments and recovery
procedures can still find their files. The following are **local-only and
excluded from Git's public index**:

- `build/`, `work/`, `linux-next/`, `ext/`: outputs and dependency checkouts.
- `hw-dumps/`, `live-telemetry/`: raw machine data and test records.
- Root phase reports, handoff/session notes, and private agent configuration.
- Legacy `tools/`, `dts/`, and unselected patch experiments.
- Firmware, images, compiled modules, archives, private configuration and keys.

The root ignore policy is an allowlist. Adding a new public file requires
updating both `.gitignore` and `PUBLIC_FILES.txt`; this keeps an ordinary
`git add .` from staging the private workspace again. Explicit `git add -f`
can bypass ignore rules, so also run the index checker before committing.

The preparation backup lives at `.local/public-prep/`. It includes the original
Git index and tracked-file inventory. No working data was deleted. The existing
`.git` object store can still contain previously staged private blobs: **share a
clean clone or Git-generated source archive, never zip this entire workspace or
copy its `.git` directory to distribute it.**

The current public organization does not modify the device, select a boot slot,
or migrate builds to the tablet.
