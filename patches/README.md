# Selected review patches

These are original, numbered review references from the investigation. They
retain their upstream source context and licensing. **They are not a complete
or independently ordered patch series.**

Use the aggregate [kernel series](../kernel/patches/series) against the pinned
base when preparing a checkout. Do not apply these again on top of it.

| Reference | Change |
| --- | --- |
| 34 | UCSI connector teardown and synchronous ath12k scan completion |
| 35 | Audio readiness after callback registration |
| 36 | Userspace-controlled CDSP startup order |
| 38 | USB re-probe when DP-only ownership becomes known late |
| 40 | GPU runtime resume before restarting the scheduler |
| 41, ath12k | Freezable firmware-recovery workqueue |
| 41, device tree | USB aggregate-NoC AXI clock dependencies |

The aggregate also contains earlier display, PHY, audio, input and camera
bring-up work. Withdrawn drafts and raw experiments remain local-only.
Patch 40's causality is unproven by the successful controls; the clock patch
requires binding cleanup. See [status](../docs/status.md) before reusing them.
