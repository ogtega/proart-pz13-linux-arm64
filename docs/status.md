# Hardware status and validation limits

Hardware evidence below is from October 2026. It describes one PZ13 HT5306QA;
it is not a compatibility claim for other Snapdragon laptops or board revisions.

## Best recorded sleep configuration

Image85 + p11, with WoWLAN disabled before suspend, returned from two real s2idle
cycles on each of three consecutive fresh boots. The second request followed
the first return by about five seconds. Power-button wake was observed on five
cycles and touchpad/USB wake on one. Both speakers were attached after return,
and the recorded journals contain no targeted kernel fault signatures.

Two runner results initially said FAIL because human wake-up occurred after the
observer timeout. Retained journals confirm two suspend exits on each boot.
The second boot did not complete the prescribed GPU-loaded 120-second
post-resume soak. The third had a separate loaded soak on the same boot.
These qualifications matter: this is useful evidence for the WoW-off workaround,
not a claim of full production reliability or proof of deep platform collapse.

## Open issues

- **WoWLAN wake/resume:** WCN7850 became inaccessible during WoW sleep in failed
  tests. Subsequent PCIe/ath12k recovery could hang the system. Firmware failure
  is implicated; the underlying cause is not established.
- **Intermittent suspend-entry reset:** later instrumentation localized recorded
  deaths to regular device suspend (`dpm_suspend`). Earlier late/noirq labels
  were recorder artifacts. Rapid re-suspend is not required. Several proposed
  fixes failed repeated tests; the issue is still open.
- **GPU resume:** a scheduler/runtime-PM ordering fix is included. Tests with and
  without it both passed the diagnostic workload, so that workload did not prove
  it fixes the original reset.
- **USB device tree:** p11 adds missing aggregate-NoC AXI clocks. It fixed an
  observed controller-dependency failure, but its eleven-clock binding needs
  cleanup before an upstream submission.
- **Audio:** resume can require userspace recovery. Speaker attachment alone
  does not establish audible output.
- **Cameras:** sensor streaming is bring-up functionality; image tuning and rear
  autofocus are incomplete. The IR sensor is not supported by this tree.
- **Hibernation and long-term battery behavior:** not validated by this release.

The November 13 read-only check found the development tablet running Image74;
Image85/p11 remained in a separate boot entry. Installed boot-slot selection
must not be confused with the test results above. This repository never selects
or overwrites a boot entry automatically.
