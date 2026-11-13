# Contributing

Start with [known issues](docs/status.md) and the [source workflow](docs/development.md).
Keep one hardware hypothesis or fix per change. Describe the trigger, the change
in behavior, the exact kernel/DT/firmware configuration, and what was actually
tested. A passing diagnostic mode is not a passing real sleep/wake cycle.

For suspend reports, include:

- Board model, kernel commit/configuration, patch set, and firmware versions.
- Whether WoWLAN was enabled and which wake source was used.
- Whether this was the first sleep after boot or a rapid repeat.
- Whether recovery was spontaneous, a short Power press, or a forced reset.
- Sanitized error messages and the last reliable trace boundary.

Remove network names/addresses, credentials, user paths, serial numbers, device
identifiers, and unrelated application logs before sharing evidence. Do not
upload full ACPI dumps, firmware, coredumps, or raw journals by default.

Preserve existing kernel/device-tree licensing and attribution. New project
tooling and documentation use MIT. Upstream candidates should be separated from
diagnostic code and should follow the target subsystem's contribution process;
the aggregate bring-up patch is not an upstream submission.

Before proposing a public commit:

```sh
python3 -m unittest discover -s tests -v
python3 scripts/check-public-tree.py
git diff --cached --stat
git diff --cached --check
```

When adding a public file, update `PUBLIC_FILES.txt` deliberately. Generated
images, local checkouts, test telemetry, and raw dumps stay outside that list.
