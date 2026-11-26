# Hardware status and validation limits

Hardware evidence below covers October and November 2026. It describes one
PZ13 HT5306QA; it is not a compatibility claim for other Snapdragon laptops or
board revisions.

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

## November 14 public-source boot check

A native ARM64 GCC 15 build of the public sources booted through a separate
GRUB entry with a generated initramfs and the p11 DTB. The local configuration
used a unique release name and bootloader-supplied arguments. This confirms
boot on the development tablet, not full device or suspend reliability.

The unattended session ended at a suspend attempt after about 15 minutes at the
login screen. Its last journal messages confirm that the sensor service was
stopped and WoWLAN was disabled. A subsequent boot returned to Image74 through
the preserved fallback entry; the user reported no manual restart. No pstore
record survived, so the exact failing suspend phase and reset mechanism remain
unknown. Disabling WoWLAN alone did not prevent this incident.

The boot also exposed missing SquashFS extended-attribute support: Snap's
launcher could not obtain its required file capabilities. The public
configuration now enables `CONFIG_SQUASHFS_XATTR`. Revision 2 boot verification
confirmed that Snap file capabilities are readable and the earlier launcher
capability error is gone. On revision 3, `snap run thunderbird --version` also
completed successfully. This verifies a basic application launch, not full
confinement or GUI operation. The prompting client reaches a separate unsupported
AppArmor notification-interface error; the pinned upstream kernel lacks that
interface despite AppArmor being enabled and loading profiles. Snap reports
partial confinement support, so full Ubuntu Snap integration remains open.
The installed Snap 2.77.1 feature detector expects a `network` feature directory;
this kernel advertises `network_v8` and `network_v9` instead. This explains its
partial-support classification, but does not validate confinement behavior.
The absent `.notify` interface is a separate missing implementation, not a
disabled configuration option; see the [userspace requirements](firmware.md).
Bluetooth's initial firmware lookup failed before the root
filesystem was available, then succeeded later in boot. An installation's
initramfs should include the board's Bluetooth firmware as well as its DSP,
GPU, Wi-Fi and audio firmware.

Revision 2's initramfs includes the Bluetooth patch and board-specific NVM;
both early firmware loads now succeed. A two-second silent PipeWire playback
completed with successful speaker-codec runtime resume and no new playback
errors. This does not verify audible output. The test boot's sleep mask blocked
another 15-minute idle suspend request; suspend itself remains unvalidated.
The mask alone still allowed logind's preparation notification to briefly
disconnect NetworkManager before sleep failed. A transient sleep inhibitor was
added for this test boot to prevent those idle requests before preparation.

Revision 3 exposed a separate audio-startup problem: the login screen had only
a dummy output, while the background user session had the expected HiFi speaker
and microphone profiles. Restarting only the login screen's WirePlumber restored
its HiFi profile. Two-second silent playback through the real speaker sink then
completed successfully in each session, without new DSP errors. No microphone
capture or audible-output check was performed. The startup log includes graph
open status 24, defined as a duplicate subgraph or connection in
[AudioReach's error definitions](https://github.com/AudioReach/audioreach-engine/blob/5562c141d04d0e2c7dffe0432daff4c9bfb52445/ar_osal/api/ar_osal_error.h).
The failing startup sequence remains unexplained; this runtime recovery does
not establish a lasting fix or justify attributing it to concurrent sessions.
A subsequent overlapping restart of both idle WirePlumber instances, with
temporary debug logging, loaded both HiFi profiles without DSP errors. One
instance waited for a busy ALSA device and recovered. Normal logging was
restored; the boot-time failure was not reproduced by this test.

A subsequent authorized revision 3 reboot captured the profile failure with
targeted userspace startup logging. This time the background user session had
only a dummy output while the greeter had HiFi. Both WirePlumber instances
probed the speaker PCM concurrently: the greeter opened it, the other received
`Device or resource busy`, and PipeWire marked that session's HiFi profile
unsupported. This identifies the immediate cause of the lost profile; it does
not explain the separate DSP duplicate-graph errors. Restarting the affected
user's WirePlumber restored its speaker profile. The diagnostic removed its
logging fragment, restored normal logging and disabled its timer successfully.
A lasting fix for the probe-contention failure remains pending.
PipeWire 1.6.2's ALSA enumeration checks whether PCMs are busy before exposing
the card, but another process can open a PCM between that check and UCM probing.
After a card has been exposed, its device-close notifications do not recreate
the profile set. Thus the existing busy-device wait does not cover this race.
Both sessions can access the hardware because the background user belongs to
the `audio` group. Logged-out audio is required on the test device, so that
access policy is retained.

A [PipeWire retry candidate](../userspace/README.md#pipewire-startup-audio-candidate)
now recovers the profile after a transient busy error without changing access
permissions. Controlled failure tests and synchronized real probes distinguish
the original failure from recovery with the candidate. It also passed a
temporary test in both actual WirePlumber sessions, including silent playback,
without new kernel warnings. It has not yet been installed persistently or
validated through a boot, and it does not establish audible output or general
DSP concurrency correctness.

The power-profile daemon's initial D-Bus timeout was a startup-ordering delay:
its unit waits for `multi-user.target`, which waited about 30 seconds for
NetworkManager. It subsequently started and answered requests. Its only platform
backend is `placeholder`, with balanced and power-saver profiles and no
performance profile. CPU scaling operates independently through SCMI and
`schedutil`: a two-second CPU load in each cluster reached 3.2448 GHz without new
kernel errors. This does not validate the desktop profiles' battery savings or
long-term thermal behavior; a hardware power-profile backend remains absent.

Wi-Fi logs show unsuccessful roaming from a working 5 GHz WPA2 connection to a
6 GHz WPA3 access point, followed by reconnection to 5 GHz. A temporary,
runtime-only 5 GHz candidate filter saw no disconnects in the first four
minutes, but a blocked idle-sleep request then disconnected NetworkManager and
cleared the filter. Reconnection again failed on 6 GHz before succeeding on
5 GHz. This interrupted observation does not establish a roaming fix; the
saved network profile remains unchanged.
The client advertises SAE support, its configured authentication list includes
SAE, and the 6 GHz access point advertises SAE with hash-to-element support.
The client's `sae_pwe=2` permits that method. A WPA2-only profile is therefore
not an adequate explanation for these failures. No driver firmware crash was
recorded during the observed reconnect.

A subsequent five-minute diagnostic trace caught a voluntary roam to 6 GHz
because the supplicant estimated higher throughput there. It selected SAE,
hash-to-element and required management-frame protection, but authentication
timed out before a response reached userspace. The working 5 GHz connection
returned about 20 seconds later. This narrows the failure to authentication;
it does not distinguish an AP, radio/firmware, or receive-path fault.

With the sleep inhibitor active, the runtime 5 GHz filter was reinstated. A
scan found the same 6 GHz candidate, explicitly excluded its frequency, and
kept the existing connection: no authentication attempt or deauthentication
was recorded during that 90-second check. This is a temporary workaround;
restarting or reconfiguring the supplicant clears it. It does not restore
6 GHz support or prove long-term Wi-Fi stability.

A later scan with driver management-frame logging enabled triggered firmware
recovery, a workqueue dependency warning, and WMI command timeouts. This was
a different diagnostic condition from the earlier uninstrumented roaming
failures. The boot entry forced debug messages onto the console, and log
timestamps show substantial printing delays; the role of instrumentation in
the recovery trigger is not established. The control socket also timed out,
so the diagnostic's automatic restoration failed. Normal logging and the
5 GHz filter were subsequently restored and verified manually.

The warning identifies a concrete flaw in the recovery-workqueue flags:
`ath12k_core_reset` ran on a `WQ_MEM_RECLAIM` queue while flushing MHI's
non-reclaim queue. The only producer is the MHI crash callback; this is not
a memory-reclaim work item. The public patch now retains `WQ_FREEZABLE` and
ordering without `WQ_MEM_RECLAIM`. Revision 3 booted successfully with this
correction, working early Bluetooth firmware loads, and its sleep inhibitor
active from startup. The recovery path has not yet been exercised on that
revision, so boot alone does not validate recovery. Normal Wi-Fi selection
still timed out on 6 GHz before connecting on 5 GHz. This change is not a fix
for the firmware recovery trigger, 6 GHz authentication, or suspend reset.
At the subsequent 15-minute login-screen idle timeout, logind rejected the
suspend request with `BlockedByInhibitorLock`. No sleep-preparation network
disconnect or restart accompanied that request. This validates the test boot's
idle-sleep guard, not suspend/resume.

A short revision 3 scan trace with console debug printing disabled reproduced
the 6 GHz timeout without firmware recovery or a kernel warning. Firmware
reported successful completion of all three authentication transmissions, but
no received authentication frame appeared in the management-frame trace;
the following 5 GHz attempt received a response and connected. This does not
distinguish AP behavior from a firmware receive-path fault. The retained
Image74 fallback journal also contains failed authentication attempts to the
same 6 GHz candidate, so these logs do not establish a new-build regression.
Normal automatic band selection remains enabled on revision 3.
An uninstrumented recurrence later in the same boot failed authentication on
6 GHz and restored the 5 GHz connection about 19 seconds after the attempt
began, without a recorded kernel warning or firmware crash. The user describes
intermittent failure and recovery rather than a consistently working baseline.
These captures have not demonstrated a successful 6 GHz connection; recovery
on 5 GHz must not be mistaken for successful 6 GHz authentication.
During the five-second authentication wait, the driver received 16 beacons on
the 6 GHz channel, all with zero receive-error status. No other management
receive event was logged in that interval. This rules out total loss of beacon
reception during that capture, but does not establish where the authentication
response was lost or whether the AP sent one.
For unicast frames requiring acknowledgement, the pinned ath12k driver maps
the observed zero transmit-completion status to `IEEE80211_TX_STAT_ACK`.
This is firmware-reported link-layer acknowledgement, not a successful SAE
exchange or an independent over-the-air capture.
A subsequent four-hour log review recorded 35 authentication attempts to the
main 6 GHz candidate and 11 to another candidate previously observed on that
band, with no successful association to either. All 21 successful associations
were to the 5 GHz access point. NetworkManager completed initial startup after
about 72 seconds, exceeding its wait-online service's default 60-second limit.
The failed wait-online unit therefore reflects the delayed connection; hiding
that unit failure would not repair the wireless problem.

The reported access point is Google Nest Wifi Pro model G6ZUC, running
3.78.518349. On November 14, Google's
[firmware version table](https://support.google.com/googlehome/answer/13800967?hl=en)
still listed that version as current. Its
[October 29 release notes](https://support.google.com/googlehome/answer/15962877?hl=en)
mention client-steering and supplicant stability improvements without identifying
a firmware build or a matching 6 GHz authentication fix. These notes do not
establish that the router is outdated or explain the captured failure.

## Infrared-camera investigation

The board-source notes identify a Himax HM1092, but the pinned tree contains
neither its driver nor a sensor node. A proposed
[October 25 HM1092 v8 series](https://lists.openwall.net/linux-kernel/2026/10/25/619)
provides a Qualcomm/devicetree configuration tested by its authors on a
different ASUS model. In an isolated copy of this project's pinned source,
all three patches applied and the sensor and V4L2 CCI helper objects compiled
with `W=1`. This is source compatibility evidence, not PZ13 hardware support;
the candidate is not part of the public patch series or installed kernel.

The candidate selects `V4L2_CCI_I2C`, which the current configuration omits.
PZ13 integration still needs verified CSI routing and power sequencing. The
unused IR bus currently specifies 1 MHz; the
[HM1092 specifications](https://www.himax.com.tw/products/cmos-image-sensor/image-sensors/hm1092/)
limit its I²C interface to 400 kHz. The other board's device-tree example is
not a substitute for verifying this tablet's supplies, clock and endpoint.
