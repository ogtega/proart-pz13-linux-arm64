<!-- SPDX-License-Identifier: MIT -->
# PZ13 source audit and hardware test plan

December 17–21, 2026 · ASUS HT5306QA · X1P-42-100 (Purwa)

This audit compares [the public inputs](../kernel/manifest.json) at `ef69721`
with the patched Linux tree, previously collected PZ13 results and four recent
boot journals. Paths under `drivers/`, `arch/`, `net/` and `sound/` refer to
the **patched** `next-20261014` tree. Board refers to
[the PZ13 DTS](../kernel/dts/x1p42100-asus-proart-pz13.dts).
[The aggregate](../kernel/patches/pz13-next-20261014.patch) is the only kernel
patch in the series. Upstream proposals below are comparisons, not a series to
apply. The initial suspend trials used separate builds. The later
[microphone build](build-validation.md#december-19-2026-microphone-test-kernel)
and [combined candidate](#combined-suspend-and-microphone-candidate)
updated the public inputs. Normal boot order stayed unchanged.

## Start here

| Priority | Evidence | First check |
| --- | --- | --- |
| [Reset evidence](#resets-after-late-usb-host-registration) | Three resets after charging began, one on battery and an Image74 loss without primary USB host registration. Two warm restarts lost recorder markers. | Capture device suspend and resume progress independently before reproducing a reset |
| [Login freeze](#login-freeze) | Confirmed DRM rejection, suspected handoff bug | Recreate inherited plane assignments with a fresh compositor |
| [Wireless](#wi-fi-and-bluetooth) | Missing board variant and seven repeated resume warnings | Verify board selection and fix object lifetime in separate trials |
| [Suspend](#battery-wake-before-primary-usb-registration) | Two timed wakes in RAM with first primary USB registration between them | Check repeatability, wireless recovery, external devices and battery drain |
| [DSP and sound](#dsp-startup-sound-and-sensors) | Reproducible false success and empty channel mask | Mock startup, routing and power loss without audio I/O |
| [Cameras](#cameras-and-video) | Local hardware description differs from Purwa work | Review binding, PHY indices and driver together |
| [Battery and peripherals](#battery-thermal-input-and-storage) | Missing threshold readback wiring and a repeated HID mismatch | Check SDAM before policy runs and validate folio report structure |

## Initial four-boot comparison

| Boot in chronological order | Observations | Interpretation |
| --- | --- | --- |
| December public-source test, p11, sleep guarded | Reached GDM. After login the desktop stopped updating while SSH and Mutter responded. 204 page-flip failures and 42 direct CRTC switch diagnostics. Turning displays off and on released the planes and restored updates. The journal later ended without a system shutdown or suspend request. | The display failure has a concrete cause. The subsequent restart remains unexplained. A greeter user manager stopping is not PID 1 shutting down. |
| First Image74 fallback | Successful dual-display login after removing the saved external-only profile. One CDSP assertion about 0.42 seconds before the first kernel suspend entry. Three recorded s2idle returns. | A recoverable DSP crash can occur before sleep. |
| Next Image74 boot | Four s2idle returns. CDSP asserted about 8.4 seconds **after** the first return. On a fifth request the hook recorded sensors stopped and Wi-Fi wake off, then systemd started suspend. No kernel entry or return survived in the journal. | A second distinct unexplained boot boundary. The last userspace line cannot locate the failing kernel callback or rule out manual intervention. |
| Current Image74 at inspection | No failed system units, taint 0, both DSPs running. Early Bluetooth lookup failures, SoundWire/AudioReach investigation still open, SquashFS xattr errors and a CDSP subsystem timeout. | A usable fallback has gaps that differ from the test build. |

All seven recorded returns had an ath12k hwmon child registered while its
parent PHY was asleep and duplicate debugfs entries. All seven also logged
successful ADSP sleep entry and exit **sends**. Only two intervals show a
subsequent Wi-Fi association before the next suspend or journal end, at 17.18
and 17.49 seconds after kernel exit. Neither meets a 15-second target even
before DHCP. The other five are unclassified. Network availability, IP
readiness and actual traffic were not measured. These are observations from
ordinary use, not controlled trials or an estimated success rate.

## Recommended order

1. Preserve the working fallback and dual-display layout. Make reset evidence
   reliable. Reproduce the compositor handoff in a mock KMS environment.
2. Fix independently reproducible failures first. Start with the CDSP helper,
   DPU ownership tests, ath12k object lifetime and SoundWire error paths.
3. Separate the Wi-Fi board-data comparison, display handoff, USB events and
   awake cluster-idle experiment. Give each one an unchanged control.
4. Resume sleep testing only with independent recovery, explicit authorization
   and useful reset evidence. Keep Wi-Fi wake off initially. Capture actual
   idle residency and post-wake usability separately.
5. Migrate cameras, DSP media paths and userspace integration independently.
   Keep the battery, EC and input work separate from risky sleep experiments.

## Boot and reset evidence

**Loader.** The November standalone GRUB entry could list whole disks, then
listed partitions after `insmod part_gpt`. The primary and fallback shared
that dependency. The separate December loader preloads GPT, ext and FAT
support and returns to firmware on failure. It booted once. The original
Image74 firmware entry remains first and the broken experimental entry was
outside the default order. Keep fallback independent of the experimental
loader. In addition to Linux hashes, compare each final file through GRUB's
filesystem reader. One staging copy of the initramfs differed at an extent
boundary. A contiguous replacement passed. Reproduce with a synthetic
fragmented ext4 image before assuming all fragmented files are affected.

**Command line.** The public [config](../kernel/config.pz13) still forces a
verbose bring-up command line with `keep_bootcon`, `ignore_loglevel` and
`panic=0`. The December build explicitly cleared `CONFIG_CMDLINE`. A build
using the public defaults can ignore loader-provided recovery arguments.
Verify the resolved config and effective command line for each trial, including
root, sleep mask, inhibitor and panic policy. Avoid high-volume console
tracing given the earlier timing disturbance during Wi-Fi diagnostics.

**Recorder.** Board lines 41–62 reserve 1 MiB for ramoops in an early free
memory range. All four boots report uncorrectable header errors and there
was no retained report in pstore or its systemd archive at inspection.
Linux reservation alone gives no guarantee that firmware preserves the bytes.
In two subsequent controlled warm reboots, neither test pmsg marker appeared
in either location. Both boots reported ten uncorrectable header errors.
Check the write path and early boot handling before relying on this recorder.
Distinguish warm restart, watchdog
and power-loss retention. Until then, use a second machine for low-rate
monotonic PM callback breadcrumbs with a boot identifier and completion
marker. Distinguish transport loss from CPU failure. A KVM depending on the
same USB/DP stack cannot prove a platform reset. Empty pstore excludes no cause.

### Separate four power failures

| Symptom | Code and evidence | Discriminating experiment |
| --- | --- | --- |
| Awake reset | PSCI OS-initiated mode is active. `hamoa.dtsi:454–463` retains CL5 on both Purwa clusters. A [CL5/DC ZVA RFC](https://lists.openwall.net/linux-kernel/2026/06/04/1865) reports improvements on two other X1P-42-100 models. | Compare normal workloads on a board-only DT retaining CL4 on cluster_pd0 and cluster_pd1, leaving CPU and system domains intact. Verify the live topology, count unexpected resets per awake hour and measure the power cost. No deliberate crash workload. |
| Entry reset | Prior PZ13 instrumentation placed some losses in regular `dpm_suspend`. An idle-restricted run also failed there. The newest incomplete request has no phase evidence. | Record paired PM callback start/end, CPU, stage and elapsed time, with the same async setting and peripherals. Test the implicated device group only after repeatable localization. A last-started callback alone is insufficient. |
| Resume hang | Separate failures include a lost WCN7850 link under WoW and display completion stalls without a compositor. | Check PCIe reachability before firmware recovery. Capture blocked tasks for the display case. Avoid repeated driver rebinding after a link loss. |
| Sleep drain | Zero AOSS, CX and DDR counts on the current awake baseline. Earlier sleep studies showed poor collapse. A return to the desktop cannot measure residency. | Compare pre/post count and duration deltas for APSS, AOSS, CX and DDR, wake IRQs, elapsed wall time and battery energy with KVM disconnected. Start with short attended physical wakes. |

**Follow-up on awake idle.** Removing CL5 from the two cluster references
leaves the parent system domain able to request SS3. The PSCI idle path in
`drivers/cpuidle/cpuidle-psci.c` uses the domain state even outside s2idle.
Five seconds of Image74's `psci_domain_idle_enter` trace included 196 requests
for `0x0200c354` with s2idle false. These are requests, not proof of residency.
The second CL4-only C boot ended abruptly at the greeter. There was no
retained evidence establishing which idle state, if any, caused the restart.

Trial D reused C's Image, modules, firmware and initramfs and deleted only
`domain-idle-states` on `&system_pd`. Its trace showed only `0x4` and
`0x01000044` in the same sampling window. APSS reported no collapse.
Two short D boots passed three logins with sleep blocked. Both rejoined
6 GHz using SAE and completed a local transfer, a 600-frame Wayland
Vulkan run and low-level speaker playback with advancing hardware counters.
Both logged two greeter page-flip failures, with none in the user sessions.
The second boot required cycling the external output to restore KVM video.
The KVM retained the custom 2880×1800 mode across reboots. Its input can
report no signal while Linux still reports connected and enabled.

Removing SS3 can increase awake power consumption. Battery energy decreased
while the driver reported charging. The external power supply and workload
were not controlled. Do not infer suspend behavior, causality or a long-term
reset fix from these observations.

For power leakage, trace the TCSR clock controller's `RPMH_CXO_CLK` prepare
through `phy-qcom-qmp-pcie.c`, `mfd/syscon.c` and `regmap-mmio.c`. A historical
extra prepare on `bi_tcxo` is a lead. Identify the last outstanding consumer
before changing shared clock code. Check LPASS macro votes and ADSP activity
separately. The [other X1 sleep investigation](https://github.com/justririll/x1e-sleep)
is a comparison. The [EL2 timer proposal](https://lkml.rescloud.iu.edu/2611.2/20824.html)
uses a different timer environment. The tested PZ13 boots at EL1. Keep
`qcom,no-alarm` because the PMIC alarm IRQ was denied to Linux. A virtual timer
experiment must prove wake through actual collapse and correct cancellation.
Keep hibernation, hybrid sleep and suspend-then-hibernate masked. The kernel
option alone establishes neither a safe resume image nor device restoration.

### December sleep trials

These measurements used separate experimental boots with CL5 and SS3
omitted, serialized PM callbacks, onboard sound enabled and WoWLAN off.
Image74 remained the recovery default. The kernel's success counter also
increments for PM debug tests. Count a real cycle only with `pm_test=none`,
a paired `machine_suspend[1]` trace on the boot clock and an unchanged boot ID.
Compare the interval with the increase in boottime minus monotonic time.

On D, freezer, devices and platform tests returned. The last two recorded
3,254 and 3,385 paired callbacks respectively. The devices test needed an
external display cycle to restore capture. The platform test reproduced a
Wi-Fi PCIe L2 timeout, a hwmon registration under a suspended PHY and two
duplicate debugfs files. All three also occurred during real sleep.

The first D sleeps lasted 3.18 and 26.66 seconds. Both ended early on the
USB D+ interrupt for the NanoKVM port. Their endpoints were 120 seconds
apart. After pausing automatic pointer movement on the KVM, D slept for
46.51 seconds and woke at the first scheduled USB remote wake. This is
consistent with synthetic input causing early wake. The IRQ identifies
the controller and cannot identify an individual HID report. D invoked
the system sleep helper directly with the existing hooks, outside logind.
Wi-Fi re-associated but dropped again briefly on one run.

An initial ath12k experiment (E) excluded hardware advertising multi-link
operation. It reproduced both registration problems in the platform test.
In `ath12k_core_hw_group_set_mlo_capable()` even a single WCN7850 can
advertise that feature. Device count and multi-link support are separate.
E also woke after 95.47 seconds with the same registration warnings.

F retained thermal and debugfs registrations during recovery on a
suspend-capable single-device group outside explicit reset. The driver
still rebuilds the data path. The MLO setup error path must remove
retained thermal registrations before unregistering the MAC. Forced
firmware failure, setup rollback and multi-device behavior remain untested.
This patch is an experiment outside the default public series.

F used logind, with NetworkManager receiving sleep and wake notifications.
The first two returns took 16.77 and 16.79 seconds from kernel suspend
exit to NetworkManager reporting global connectivity. On the next boot,
the first completed post-wake scan took 16.10 seconds from
`mac80211:drv_hw_scan` to `mac80211:api_scan_completed`. Association
followed soon afterward. Count only successful scans starting after
`machine_suspend` ends. Entering sleep can cancel an ongoing scan.

| F boot | First sleep (s) | Second sleep (s) | External video after unlock |
|---|---:|---:|---|
| 1 | 18.281 | 32.787 | Both returned |
| 2 | 19.418 | 69.096 | Second required cycling the external output |
| 3 | 10.109 | 129.902 | Both returned |

All six cycles woke on the scheduled NanoKVM USB signal with automatic
pointer movement paused. No boot ID changed within a pair. The traces
contained 20,320 callback starts with matching successful returns by
device. The Wi-Fi sensor inode survived each cycle, temperature reads
worked and neither registration warning recurred. The Wi-Fi PCIe L2
timeout persisted on every cycle. NetworkManager reported connectivity
16.75–16.79 seconds after PM exit. Four traced scans took 16.087–16.103
seconds. Each return passed an 8 MiB transfer, 600 frames of Wayland
Vulkan and quiet playback with advancing hardware counters. Capture
recovery on boot 2 preceded those workload checks. Playback counters
cannot establish acoustic quality.

APSS, AOSS, CX and DDR sleep counters stayed at zero. These are short,
attended s2idle results with the KVM attached and a restricted idle
policy. They leave battery drain, lid behavior, physical power-button
wake, rapid re-suspend, overnight sleep and the intermittent entry reset
unresolved. They do not justify changing the default boot or enabling
unattended suspend. Retest without synthetic input and with a physical
wake source before depending on the tablet away from the test setup.

### Separating the PCIe timeout from system sleep

The Wi-Fi endpoint and root port both selected D3hot. The controller at
`1c08000.pcie` still reported LTSSM `0x11` (L0) when its L2 wait expired.
In this tree `dw_pcie_suspend_noirq()` waits up to 10 ms for L2 idle or
detect, warns and proceeds with link shutdown. Its callback returned
success and the Wi-Fi reference clock was unprepared before CPU suspend.
The warning alone cannot tell us whether WLAN_EN or the supplies stayed on.
See the [DesignWare discussion](https://lkml.rescloud.iu.edu/2602.2/01623.html).

One possible contributor is shutdown order. With WoWLAN off, the ath12k
late suspend path can stop MHI and reset the radio before the host asks
for L2. In one J trace its late callback completed 81.7 ms before the
controller's noirq callback started. Older PZ13 tests with WoWLAN enabled
lost the warning but still showed no platform residency. Later tests
found that mode could wedge the device. Keep WoWLAN off. The traces
cannot establish whether the endpoint sent an acknowledgement.

On a [Yoga Slim 7x hibernation test](https://lists.openwall.net/linux-kernel/2026/10/12/1513)
the same PCIe4 timeout and L0 state occurred with ath12k unloaded and
the card in D0. That case used a different board and sleep path. It
weakens the hypothesis that the ath12k suspend callback is necessary
for this symptom across X1 devices. On the PZ13 the warning persisted
even during measured D4 residency. Keep the warning visible and test
the link shutdown independently of the system sleep counters.

Trial G restored SS3 for suspend while keeping the clusters at CL4.
Trial H also allowed CL5 during suspend. Both excluded the new states
from runtime idle, following the [X1E sleep investigation](https://github.com/justririll/x1e-sleep).
H used an experimental device-tree property outside the public series.
Its CPU traces recorded six core requests, one CL5 (`0x01000054`) and
one SS3 (`0x0200c354`). The system domain recorded no rejection.
APSS, CXSD, AOSD and DDR counters still showed no residency.
These tests used s2idle throughout. The separate firmware `deep` mode
has a reset history on this tablet.

The PCI host walks the whole bus in `pci_host_common_d3cold_possible()`.
A wake-enabled root port capable of PME from D3cold can cause DesignWare
to skip endpoint power-off even when the Wi-Fi endpoint has wake disabled.
On H we traced the GPIO writes and regulator events across suspend.

| Temporary setting on H | Observed before CPU suspend |
|---|---|
| Bluetooth off, port wake enabled | PCIe reset asserted, WLAN_EN stayed high |
| Bluetooth on, port wake disabled | WLAN_EN went low, shared supplies stayed on |
| Bluetooth off, port wake disabled | WLAN_EN and the 3.3 V enable went low, all three WCN regulators reported disable |

The third test slept for 38.164 seconds and reversed the sequence on
resume. These events establish driver actions. Physical voltages were
not measured. All three runs still logged the L2 timeout and showed zero
platform residency. Disabling Wi-Fi L1 separately also left the warning
intact. Port wake, Bluetooth and L1 were restored. Keep USB remote wake
independent of this experiment. No change to wake policy is shipped.

### Tracing the oscillator vote

Trial I used the active and wake variants of seven clock inputs for the
USB PHYs, TCSR and two Type-C retimers. The awake prepare count for
`bi_tcxo` fell from twelve to one. The remaining divided oscillator fed
the GCC and display branches. The actual RPMh request cache showed the
following values both with the radio on and after WCN supply shutdown.

| Resource | Sleep | Wake |
|---|---|---|
| CX and MX | 0 | 0 |
| XO at `0x300e0` | 3 | 3 |
| Retimer enables at `0x45004` and `0x45104` | unset | 1 |

In `drivers/clk/qcom/clk-rpmh.c`, the aggregate starts at zero. The
first active-only request leaves the sleep bit unchanged. The driver
therefore sends no initial zero for that bit. In `drivers/soc/qcom/rpmh.c`,
`is_req_valid()` skips a pair when the values are equal or either one is
unset (`UINT_MAX`). Trace the flush decisions along with the commands.
A missing command can mean either of these things.

J changed the divided XO parent and initialized the three missing sleep
values on the PZ13. The trace showed all three zero sleep commands with
matching wake levels of 3, 1 and 1. The 58.442-second radio-off run also
showed all three WCN regulators disabling. A separate 30.899-second run
disabled wake temporarily on the keyboard USB controller. Both multiport
reference clocks unprepared before sleep and returned afterward. The
hardware counters remained at zero in both cases. These are software
requests and device transitions. Neither proves physical clock gating.

In the final 117.843-second test, the radio supply sequence, multiport
clock release and zero sleep votes occurred together. The USB signal
from the other controller woke the tablet. Wi-Fi connectivity returned
about 17 seconds after PM exit. The mirror, an 8 MiB transfer, 600 Vulkan
frames and low-volume playback with advancing hardware counters passed.
All temporary wake settings were restored.

| Trial | Completed s2idle cycles | Longest (s) | Limitation |
|---|---:|---:|---|
| G | 3 | 23.220 | SS3 request with CL4 |
| H | 6 | 75.034 | CL5 and SS3 requested without recorded platform residency |
| I | 3 | 104.326 | External capture needed cycling at login and after the longest sleep |
| J | 4 | 117.843 | Clock commands confirmed, no recorded platform residency |

The first 16 cycles across these four boots had 54,166 paired, successful
device callbacks. All had NanoKVM attached and WoWLAN disabled.

### Battery comparison with NanoKVM attached

Two additional cycles on the same J boot kept the lid open and used the
original radio and USB wake settings. The tablet reported discharging
with external power offline. Synthetic pointer movement was paused for
the tests. Both cycles woke on the scheduled USB signal, with 3,385
successful callback pairs each. Wi-Fi connectivity returned about
16.8 seconds after PM exit.

| J baseline | Time in s2idle | APSS, CXSD, AOSD and DDR count changes | Capture after unlock |
|---|---:|---|---|
| Powered, first run | 19.845 s | All zero | Returned |
| Battery, short | 20.522 s | All zero | Returned |
| Battery, longer | 303.078 s | All zero | External output needed cycling |

All three runs released the same 112 distinct clocks and three regulators
before CPU suspend. All logged the Wi-Fi L2 timeout. In the longer
battery test, the gauge fell from 44.84 to 44.56 Wh over 307.077 seconds,
about **3.28 W** including entry and resume. This single measurement
includes any power supplied to attached accessories. It cannot predict
standalone or overnight drain. Both display controllers were active after
wake despite the missing KVM signal. Cycling DP-1 restored the mirror.

### Battery comparison with NanoKVM disconnected

With the charger and KVM disconnected, the detachable keyboard attached
and the lid open, the same J boot spent 438.599 seconds in s2idle.
IRQ 150 (`pmic_pwrkey`) woke the tablet. The internal panel returned at
2880×1800, network connectivity returned 16.77 seconds after PM exit,
and an 8 MiB transfer passed. All 3,299 device callbacks returned success.

| Battery test | Gauge change | Measurement interval | Average draw |
|---|---:|---:|---:|
| KVM attached, USB wake | 0.28 Wh | 307.077 s | 3.28 W |
| Keyboard only, power key wake | 0.12 Wh | 442.458 s | 0.98 W |
| Tablet alone, power key wake | 0.20 Wh | 572.302 s | 1.26 W |

Detaching the keyboard left only the USB root hubs. With the same radio
settings, the tablet spent 568.541 seconds in s2idle and woke on IRQ 150.
All 3,223 callbacks succeeded. The internal panel returned at 2880×1800
and NetworkManager reported global connectivity 16.81 seconds after PM
exit. An 8 MiB transfer passed. This brought J to eight successful
resumes on one boot. The L2 warning appeared in all eight.

These are single samples including entry and wake. The difference
includes any accessory load and changes in display and USB state.
The run with just the keyboard attached captured 11 additional clock
releases and the eDP regulator disabling before `suspend_enter`. The other two traces
recorded the panel supply enabling on resume but missed its earlier disable.
The traces cannot establish that the panel stayed powered during sleep.

The PCIe L2 warning persisted. CL5 and SS3 were requested and all three
clock sleep votes were zero. APSS, CXSD, AOSD and DDR showed no increase.
The lower measured draw does not establish deep platform sleep. The RTC
alarm belongs to the ADSP in `hamoa-pmics.dtsi`. Keep Image74 available
and leave unattended suspend guarded.

The first CPU to return from PSCI can log its exit while timekeeping
is still frozen. Check `timekeeping_freeze` and `machine_suspend` pairs
before interpreting that timestamp as evidence of a rejected request.

### Checking the DDR measurements

On J, all ten DDR frequency rows reported a count of one and zero
duration after the eighth resume. All four low-power rows also reported
zero duration. The running `/soc@0/sram@c3f0000` node lacks `qcom,qmp`
even though the AOSS controller is bound. In
`drivers/soc/qcom/qcom_stats.c`, `qcom_ddr_stats_show()` uses this link
to request `freqsync` before reading `ddr_stats`. Treat those durations
as unverified. The separate `ddr`, `cxsd` and `aosd` records come from
SRAM and `apss` comes from SMEM. Their counts and durations stayed at
zero while ADSP and CDSP advanced.

A diagnostic build reproduced J's DTB byte for byte, then added only
`qcom,qmp = <&aoss_qmp>;` to the statistics node. A separate one-time boot
reused J's kernel, initramfs and firmware. The live phandle matched the
bound AOSS controller. Across three awake intervals of about three seconds
each, the summed frequency durations and the `0xd0` row each advanced by
about 57.6 million ticks, consistent with the 19.2 MHz timer. No QMP
errors were logged. The earlier zero durations were stale.

With NanoKVM attached, keyboard detached and external power disconnected,
the diagnostic boot completed one 21.001-second s2idle cycle. The two
DDR samples spanned 25.031 seconds including entry and resume. Frequency
durations summed to 25.030 seconds, including 21.012 seconds at 200 MHz,
the lowest listed frequency. Only `0xd0` advanced in the low-power table,
just as it did while awake. The samples bracket sleep and cannot pinpoint
the transitions. There is evidence of downclocking but no observed change
of DDR low-power state. APSS, CXSD, AOSD and the separate DDR record
remained at zero. The PCIe L2 timeout persisted.

USB wake returned to the same boot. All 3,309 callback pairs succeeded.
NetworkManager reported global connectivity 16.78 seconds after PM exit.
The 2880×1800 mirror, KVM capture and an 8 MiB transfer passed after
unlock. The statistics change is confined to the diagnostic DTB.

### Which requests survive suspend entry?

Two more battery runs on the same diagnostic boot traced the memory
interconnect, audio clocks and AOSS requests. NanoKVM was attached and
the keyboard was detached. Both runs passed the callback and trace-loss
checks. The table uses a 19.2 MHz counter. The DDR and DSP samples include
entry and resume, so their durations can exceed time in s2idle.

| USB wake | s2idle | DDR sample interval | DDR at 200 MHz | DDR 0xd0 | ADSP sleep | ADSP count increase |
|---|---:|---:|---:|---:|---:|---:|
| Before scheduled wake | 19.172 s | 23.035 s | 19.189 s | 23.037 s | 22.391 s | 272 |
| Timed wake, mouse jiggler paused | 86.716 s | 90.686 s | 86.734 s | 90.685 s | 89.983 s | 273 |

The first USB wake preceded the timer. The IRQ identifies the port but
cannot identify the input event. Pause synthetic pointer movement for
timed USB comparisons. The similar ADSP counts over very different
intervals argue against a continuous 100 Hz wake loop like the one
[reported on another Purwa laptop](https://github.com/qualcomm-linux/kernel/issues/1451).
The measurements cannot place individual ADSP wakes within the interval.

- **Memory bandwidth.** The last aggregate EBI request before CPU idle
  was zero average and 800,000 kB/s peak. The LLCC bandwidth monitor
  at `24091000.pmu` uses `QCOM_ICC_TAG_ACTIVE_ONLY` in `hamoa.dtsi`.
  That tag includes active and wake. During CPU entry the Apps RSC
  programmed MC0, SH0 and SH1 sleep commands with zero bandwidth.
  In `include/soc/qcom/tcs.h`, `0x40000000` sets the commit bit alone.
  These are the local requests. Other controllers can still hold votes.
- **Audio.** Both `LPASS_HW_MACRO` and `LPASS_HW_DCODEC` had zero
  enable counts at both ends, with no enable events in either trace.
  Read individual `clk_enable_count` files. Reading `clk_summary` can
  temporarily resume providers via `clk_pm_runtime_get_all()` and showed
  six references here. The codec and pin controller drivers already use
  runtime clock management in this tree.
- **CPU and firmware.** Both cluster CL5 counters and the system SS3
  counter advanced once per run with no new rejections. All CPUs
  started at EL1 with a virtual architectural timer. A
  [Galaxy Book4 Edge investigation](https://github.com/n1c0la84/book4-edge-linux/blob/main/docs/power.md)
  reports different behaviour with a different boot environment. That
  comparison motivates checking the timer and PSCI result on this board.
  It does not establish the same cause here.

All three diagnostic cycles logged the PCIe L2 warning. None advanced
APSS, CXSD, AOSD or the separate DDR counter. After the longest run
Wi-Fi returned in 16.75 seconds, an 8 MiB transfer passed and both
the mirror and KVM capture returned. Unattended sleep remains guarded.

### Timing the PSCI calls on the PZ13

Trial K added an optional trace event around `psci_cpu_suspend_enter()`
in the CPU idle driver. It read the architected counter before and after
the call, recorded the Linux return code, and sampled the EL1 virtual
timer control and compare registers at entry. It made no timer writes.
The DTB matched J DDR byte for byte. Only the release suffix changed in
the resolved build configuration. The trace patch is a private diagnostic
outside the public series.

Both battery tests used timed NanoKVM wake with automatic mouse movement
paused. Each CPU made one call per test. Six requested a core state, one
requested CL5 and one requested SS3. All 16 calls returned zero. The
overlap column measures time from the last CPU entering the wrapper to
the first CPU returning. The trace clock and architected counter measure
different boundaries, so small differences are expected.

| s2idle | Eight-CPU overlap | SS3 call | DDR at 200 MHz | Wi-Fi after PM exit | KVM capture |
|---:|---:|---:|---:|---:|---|
| 23.525 s | 23.521 s | 23.524 s | 23.537 s | 16.73 s | Needed DP-1 cycling |
| 66.865 s | 66.863 s | 66.866 s | 66.878 s | 16.91 s | Returned directly |

This rules out a rapid loop of rejected SS3 calls in these samples.
The wrapper cannot show which firmware layer waited or whether the
hardware powered down. No APSS, CXSD, AOSD or DDR residency was recorded.
All 6,616 device callback pairs succeeded. Both cycles logged the Wi-Fi
PCIe L2 timeout. An 8 MiB transfer passed after the second wake.

On the SS3 caller, the virtual compare value was already about 317 µs and
169 µs behind the counter in the two tests. All CPUs had `CNTV_CTL_EL0`
equal to zero. The virtual timer was disabled, so a past compare value
alone does not demonstrate a pending interrupt. See the
[Arm Generic Timer guide](https://developer.arm.com/-/media/Arm%20Developer%20Community/PDF/Learn%20the%20Architecture/Generic%20Timer.pdf).
Trial L below checks a future compare value under the same boot policy.
Neither the host timer state nor a particular firmware veto is visible
in K's samples.

### Why a successful CPU call can leave DDR active

K uses the upstream state IDs `0x4`, `0x01000054` and `0x0200c354`.
Both PSCI StateType encodings have the power-down bit clear. Linux
takes the retention branch. Keep these IDs unchanged. A zero return
cannot tell us whether physical power-down was attempted. Qualcomm's
[Gunyah OSI implementation](https://github.com/quic/gunyah-hypervisor/blob/bed2973c2b70b795c71e11581471cee6b11484aa/hyp/vm/psci_osi/src/psci_osi.c#L964-L1112)
checks other virtual CPU votes and can retry a denied request or idle.
The [timer implementation](https://github.com/quic/gunyah-hypervisor/blob/bed2973c2b70b795c71e11581471cee6b11484aa/hyp/vm/arm_vm_timer/src/arm_vm_timer_thread.c#L155-L204)
excludes disabled and masked timers from wake selection.

On K, `sbsa-gwdt` was bound to `1c840000.watchdog`. The
[X1 EL2 overlay description](https://lkml.iu.edu/2601.3/08982.html)
identifies this watchdog as emulated by Gunyah. This is indirect
evidence. The shipped version and the physical decision remain unknown.
Of 92 visible `state_synced` attributes, none reported zero. That check
cannot account for every firmware vote. A future diagnostic can log
the existing vendor UID query in `drivers/firmware/smccc/smccc.c`.

The [Book4 Edge November update](https://github.com/n1c0la84/book4-edge-linux/blob/main/docs/power.md)
reports 97.9% APSS, CXSD and DDR residency during 141 seconds under
stock EL1 after arming an unmasked virtual timer. Its earlier masked
test failed. The storage setup involved UFS and differs from this
tablet's NVMe. Test the timer on EL1 first. No supported reversible
EL2 handoff was established for this ASUS firmware. Changing watchdog,
interrupt routing and DSP ownership together would confound the test.

### Windows standby coordination

A historical battery SleepStudy session recorded 804.2 seconds of
hardware DRIPS in 833.6 seconds with power-button wake. This establishes
that the board can sleep deeply under Windows. Linux and Windows report
different counters. In two separate short USB wake traces, each session
had six paired `PEP0._DSM` calls. Their timing fits display off, sleep,
brief return, sleep again, wake and display on. The arguments were absent
and neither short session established hardware DRIPS.

[Microsoft's firmware notifications](https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/modern-standby-firmware-notifications)
distinguish display (3/4), lowest power (5/6) and sleep (7/8).
The ASUS methods conditionally send embedded controller messages and
also forward the function number tagged `MSBN` to the Qualcomm ACPI
bridge. K completed two paired ADSP prepare and resume sends with all
four transfers returning zero. That proves transport success only.
Correlate a long Windows trace with actual residency and identify the
bridge consumer before considering any EC command. No replay was tested.

### Deep sleep with an unmasked virtual timer

Trial L used K's device tree and changed only the release suffix in
the resolved kernel configuration. The private diagnostic ran at EL1
on this board inside the s2idle CPU driver. It borrowed only a stopped
virtual timer. For each modified case it set the compare value 2^44
ticks ahead, about 10.6 days at 19.2 MHz. It recorded control and
compare values before PSCI and checked restoration immediately after
return. This synthetic deadline is a diagnostic. It does not implement
alarm wake or preserve a real wake schedule.

The tablet ran on battery with the keyboard detached, mirrored
NanoKVM attached and Wi-Fi wake off. Automatic pointer movement was
paused except on boot 2's first run. The first four runs used the
same initial USB wake delay. Each
had one PSCI call per CPU with eight successful returns. The baseline
compares were all between 2.34 and 3.56 ms ahead at entry. An expired
compare cannot by itself explain the earlier results.

| Boot | Virtual timer | s2idle | DDR D4 | Wake | Wi-Fi after PM exit |
|---|---|---:|---:|---|---:|
| 1 | Unchanged, disabled | 24.344 s | 0 | USB | 16.71 s |
| 1 | Future, disabled | 24.529 s | 0 | USB | 16.93 s |
| 1 | Future, enabled and masked | 25.133 s | 0 | USB | 16.84 s |
| 1 | Future, enabled and unmasked | 109.684 s | 106.452 s | Power button | 16.87 s |
| 2 | Future, enabled and unmasked, early USB wake | 17.015 s | 0 | USB | 16.74 s |
| 2 | Future, enabled and masked | 111.611 s | 0 | USB | 16.87 s |
| 2 | Future, enabled and unmasked, no USB pulses | 129.760 s | 118.398 s | Power button | 16.80 s |

In boot 1's unmasked run, D4 covered 97.05% of s2idle. The three
separate SoC counters agreed within two milliseconds. AOSD advanced
106.450 s, CXSD 106.451 s and DDR 106.452 s. The 114.500 s measurement
window also includes entry and resume. The sum of active DDR frequency
durations was 8.054 s, matching D0. D0 plus D4 accounts for the window.
APSS advanced once but its firmware record spanned only 27,478 ticks
around AOSD entry. Treat this as a transition count. Its duration
cannot serve as a second measurement of deep residency.

The PCIe L2 timeout persisted during confirmed collapse. It remains a
resume and power-management issue but cannot be an unconditional veto
on these states. The long masked control argues against elapsed time
alone. The first unmasked test on boot 2 woke from the USB PHY while
the KVM had automatic motion enabled after a restart. The IRQ identifies
the port, not which input triggered it. No D4 time was recorded. The
timer setting has not guaranteed collapse on every run.

### USB after deep sleep

On boot 1 all five scheduled USB wake signals failed to wake the tablet
during the deep run. The power button worked. All 3,309 device callbacks
reported success, yet the primary USB host at `a600000.usb` logged
`Host System Error`, port resume timed out and the KVM disconnected.
Video capture and USB input must be checked independently. A later
attempt stopped before sleep because the USB device was missing.
The next one-time boot restored the device.

Boot 2's final run reproduced deep residency without any scheduled
USB pulse. D4 covered 91.24% of s2idle. AOSD and CXSD each advanced
118.396 s, DDR 118.397 s and APSS one entry spanning 31,800 ticks.
The same USB disconnect followed 3,307 successful callbacks. Both runs
logged an Arm SMMU context fault on stream `0x1420` about 1.4 ms before
the host error. This is the primary USB stream in `hamoa.dtsi`.
`xhci-ring.c` halts the host on this error. Rebinding only the empty
xHCI child after the second failure restored the root hubs but the KVM
remained missing. A clean one-time L reboot restored keyboard, mouse,
capture and the native mirror. The timer override is off and automatic
sleep remains guarded. These trials do not validate unattended suspend.

**Timing caveat.** The two successful runs entered CXSD at 380.685 and
380.432 s on the 19.2 MHz counter, respectively 3.23 and 11.36 s after
entering the PSCI wrappers. Every other L interval ended before 324 s
on that counter. This leaves a possible dependence on boot age. Earlier
J DDR tests after ten minutes had zero D4, but used a different kernel.
The unmasked timer is a strong lead. Its necessity and the reason for
the timing remain open.

**Design for the next trial.** On a separate trial, log DWC3 state retention and
test the existing xHCI power-loss path only on system resume of this
board's primary controller. Keep the IOMMU enabled, use no USB storage,
preserve runtime PM and leave the other controllers alone. A
[DWC3 patch report](https://patchew.org/linux/20261112114053.412-1-26rote%40gmail.com/)
describes similar faults after a known core shutdown. Here wake was
enabled, so the same shutdown cannot be assumed. Do not simply disable
parent wake on L. Compare masked and unmasked runs starting after
420 counter seconds in reversed order across fresh boots. Require D4
on the deep run, working HID input, no SMMU or xHCI errors and a second
successful cycle before attempting longer standby.

### Primary USB recovery and timed wake

Private trial M used the same DTB as L. On the PZ13 it passed
`power_lost=true` to `xhci_plat_resume_common()` for the primary
controller on system resume. Runtime PM, the other USB controllers,
IOMMU mappings and wake flags were unchanged. This forces a host
reset even if state was retained. No USB storage was connected.
Do not assume that attached storage can tolerate this experiment.

An opt-in timed test changed the unmasked deadline on CPU0 only.
After the deadline the CPU requested a system wake following CPU PM
exit. The other CPUs kept their far-future compares. The test recorded
actual deadlines, PSCI returns and timer restoration. Neither this
mechanism nor its synthetic deadlines implement general RTC wake.

| First M boot on battery | Counter at entry | s2idle | DDR D4 | Wi-Fi after PM exit |
|---|---:|---:|---:|---:|
| Unmasked, 20 s | 191.66 s | 20.003 s | 8.367 s | 16.91 s |
| Unmasked, 35 s | 367.43 s | 35.003 s | 23.611 s | 16.75 s |
| Masked, timed USB signal | 459.21 s | 35.054 s | 0 | 16.73 s |
| Unmasked, 35 s | 549.22 s | 35.003 s | 23.597 s | 16.74 s |
| Unmasked, 30 s, single-channel scan | 670.57 s | 30.005 s | 18.591 s | 7.93 s |
| Unmasked, 245 s, passive single-channel scan | 784.01 s | 245.003 s | 235.307 s | 8.22 s |

CXSD started around counter second 203 in the first run. A fixed
380-second threshold is ruled out. Two similar-length runs beyond
420 seconds differed with the timer mask. The wake mechanism and
CPU0 deadline also differed. A masked run requires independent wake.

The five runs retained three KVM HID interfaces and video capture.
After the fourth, a Shift press and release sent through NanoKVM
arrived on its keyboard event node. No USB stream fault recurred.
`QSCRATCH_GENERAL_CFG` read 0xd at both ends with wake enabled and
`needs_full_reinit` clear. This does not establish that all internal
xHCI state survived. The PCIe L2 warning persisted.

The longer sixth run spent 96.0% of the suspend interval in D4.
USB input interfaces returned, but the KVM lost video even though
the desktop still reported both outputs enabled. Cycling the external
output restored capture. The tablet powered the KVM throughout, so the
battery readings include the adapter load. A battery-only idle drain
measurement requires the adapter to be disconnected.

### Separating scan time from reconnect time

Private trial N kept M's DTB and added [Uriah Welcome's ath12k scan
priority fix](https://lore.kernel.org/ath12k/20261208125130.274961-1-uriah@uriah.dev/).
It passes the driver's chosen priority to firmware. This keeps regulatory
scanning enabled. On this WCN7850, the first single-channel hardware scan
after resume took 0.17–0.18 s. With an ordinary full scan, network connectivity
returned 10.09 s after kernel suspend exit.

The first two single-channel attempts still took 13.32 s to reconnect.
Even when the supplicant had seen the previous access point within half a
second, NetworkManager waited for another full scan. The network has several
radios. A separate test scanned frequencies already seen for that network,
then requested the existing profile when disconnected. No saved connections
were edited. Measure the interval to NetworkManager's connected state
separately from hardware scan completion, association and actual traffic.

The four successive multi-frequency tests reconnected in 1.28, 1.30,
1.29 and 3.93 seconds. In the second, NetworkManager had already started
connecting, so the test skipped the explicit request. All eight cycles
on N's first boot recorded D4 residency and successful callback pairs.
After the last, NanoKVM delivered a Shift press and release, an 8 MiB
transfer passed and the mirrored display completed 600 Vulkan frames.
The scan test used a temporary helper specific to this setup. Kernel N
alone cannot reproduce its effect.

On a second boot the first suspend started near counter second 105.
The power key woke the tablet after 122.55 seconds, 117 seconds ahead
of the backup deadline. D4 accrued 111.18 seconds and the network
returned in 1.38 seconds. The internal panel came on. The external
DisplayPort receiver reported `00 00` at DPCD 0x202–0x203 despite both
outputs being enabled. Cycling the external output restored `77 77`
and KVM video. The internal panel retained `77 77`. Check sink lane
status and captured frames in addition to the compositor's output list.

On a 125-second timed repeat the external receiver showed all lanes
synchronized 0.41 seconds after PM exit and video returned. Both long
tests with NanoKVM connected drew roughly 3.3 W including transitions.

### Early wake with the keyboard detached

On the same N boot the charger, keyboard and KVM were disconnected.
The tablet had four USB root hubs and no attached USB devices. Two
different deadlines produced nearly identical early wakes.

| Multiport wake | Deadline | Time in s2idle | DDR D4 | Gauge interval | Energy used |
|---|---:|---:|---:|---:|---:|
| Enabled | 900 s | 297.673 s | 297.663 s | 301.727 s | 0.02 Wh |
| Enabled | 420 s | 297.957 s | 286.602 s | 302.082 s | 0.03 Wh |
| Disabled for this cycle | 420 s | 420.006 s | 408.228 s | 424.102 s | 0.03 Wh |
| Disabled for this cycle | 900 s | 900.004 s | 888.047 s | 904.134 s | 0.06 Wh |

Both early returns recorded IRQ 209 on this boot. Its mapping was PDC
52, `dp_hs_phy_1` on `a400000.usb`. This is USB D+ on the multiport
controller. The board DTS mentions the firmware name MP1. The physical
keyboard later enumerated on Linux root hub port **2** (see below).
With no USB 2 child the Qualcomm driver arms rising edges
on both D+ and D−. The second run also logged the IRQ through
`pm_system_irq_wakeup()`. The driver IRQ handler ran later, during
resume. Its timestamp alone cannot identify the original wake source.

Temporarily clearing wake on the empty multiport controller let the
last two tests reach their programmed CPU0 deadlines. It also changed controller
power handling, so this control cannot isolate the D+ interrupt. The
primary port and power key kept their original wake settings. Multiport
wake was restored after the test. Gauge changes include entry and exit
and are too small for a reliable overnight estimate.

The 15-minute run averaged **0.24 W** including transitions, equivalent
to about 0.40% per hour at the reported 59.5 Wh full charge. D4 accounted
for 98.67% of the sleep interval. Wi-Fi reconnected in 1.37 seconds with
the temporary scan helper. The four tablet-only tests each recorded 3,223
successful callback pairs. Both the power key and timer are independent
of the empty first port.

### Checking for USB state loss before restore

Private trial P suppressed rising-edge D+ wake only on the empty first
USB 2 port of the multiport controller during system sleep. It left D−,
SuperSpeed, attached-device and runtime wake paths in place. The bench
check exercised 64 combinations of board, controller, port, speed and
system versus runtime suspend using simulated interrupts. Only one
combination changed. This check cannot prove the keyboard wakes a tablet.

On the primary host, P compared registers with the saved values before
the reset. The command register matched and status was `0x11` across
all five powered tests. The configuration register, device context base
address array pointer and event ring segment table base all matched
after the masked control with zero D4. All three differed in each of
the four runs that reached D4. The DWC3 wrapper's unchanged scratch
register did not reveal the xHCI state loss.

With the charger and KVM attached, two runs woke early at 27.97 and
27.94 seconds on the primary port's D+ interrupt (PDC 61). That is a
different line from PDC 52. Temporarily switching off wake on just
the KVM controller allowed the 80- and 400-second timers to expire.
The latter recorded 392.43 seconds in D4. USB input, capture, an 8 MiB
transfer and 600 Vulkan frames passed afterward. The original wake
settings were restored. The initial greeter still required cycling
the external display on this boot.

Private trial Q kept P's port policy. It checked the primary controller
after the clocks and parent resumed, before restoring registers. It
requested reset on missing or changed state or bad host status. The
first two runs on one boot kept both controller wake settings enabled.

| Powered Q test | Time in s2idle | D4 | Primary host reset | Wi-Fi connected |
|---|---:|---:|---|---:|
| Masked timer, USB signal | 23.029 s | 0 | No | 1.29 s |
| Unmasked timer, CPU0 deadline | 23.003 s | 22.993 s | Yes | 1.30 s |

The USB core logged a lost-power reset only in the second run.
Afterward the NanoKVM keyboard event test, video capture, 600 Vulkan frames
and an 8 MiB transfer passed without manual display recovery. Both
runs used the temporary scan helper. The second run also reported
the primary D+ IRQ when the timer expired. A recorded USB IRQ alone
cannot establish that a USB device initiated the wake.

### Standalone Q validation

The next two runs on the same Q boot used battery power, no USB accessories
and the original wake settings on both controllers. The empty-port change
was active. Network timing includes the temporary scan helper.

| CPU0 deadline | Time in s2idle | D4 | D4 entries | Energy used | Wi-Fi connected |
|---|---:|---:|---:|---:|---:|
| 420 s | 420.006 s | 405.891 s | 2 | 0.04 Wh | 1.30 s |
| 900 s | 900.004 s | 893.744 s | 4 | 0.07 Wh | 1.41 s |

Each trace showed a single suspend interval, one PSCI return per CPU
and 3,223 successful callback pairs. The application processor sleep
counter increased once in each run. DDR last entered D4 about 297.69 s
and 897.99 s after CPU0 entered PSCI, respectively. These hardware
transitions continued while Linux stayed asleep. The measurements
do not identify what caused the intermediate transitions.

The longer run recorded **99.30% D4** and **0.28 W** over a 904.25 s
gauge interval including transitions. At 59.5 Wh full capacity this
corresponds to roughly 0.47% per hour for that sample. Afterward the
internal panel rendered 600 Vulkan frames and an 8 MiB transfer passed.
The seven-minute sample failed a separate check for idle audio clocks
after wake. The first clock enables occurred 2.28 s after the sleep
interval ended. Both clocks subsequently returned to zero. The
15-minute sample passed the original clock check.

### Delayed failure on attaching the keyboard

Q failed a later hotplug check. About 227 seconds of awake time after
the last deep resume, attaching the detachable keyboard produced an
SMMU context fault on stream `0x1400`, followed by an xHCI host system
error. This stream belongs to `a400000.usb` in `hamoa.dtsi`. The other
host was still running. The multiport host had stopped with USBSTS
`0x101d`. Its second USB 2 port showed a physical connection without
a child device in Linux. Rebinding just the stopped xHCI host brought
back the keyboard and touchpad on `1-2` (full speed, `0b05:1b6e`).
The rebind set the forced-bind taint and ended testing on this boot.

The Qualcomm driver looks up root hub children using the zero-based
PHY index plus one. Verify which IRQ fires on a key press separately.
An empty-port test must include subsequent device insertion. Clean
suspend callbacks and an apparently healthy idle host can miss this
failure.

Qualcomm's [December GDSC proposal](https://lore.kernel.org/linux-usb/20261208-usb-pcie-gdsc-suspend-v2-0-9d9ef2e48434@oss.qualcomm.com/)
addresses lost USB state during wake-capable suspend on other platforms.
In the pinned tree, `gcc-x1e80100.c` already uses `PWRSTS_RET_ON` and
`RETAIN_FF_ENABLE` for both relevant USB domains. The disable path in
`gdsc.c` leaves retention to hardware when the parent powers down.
This does not establish which block lost state on the PZ13.

### Checking both hosts with the detachable keyboard

Trial R extended Q's conditional xHCI check to the multiport controller.
It used the same DTB and retained the empty first port exception. Both
USB devices reported remote wake support and had wake enabled. The first
five runs used the charger, NanoKVM and keyboard. The last column measures
NetworkManager connectivity after PM exit with the temporary scan helper.

| Controller wake enabled | CPU0 deadline | Time in s2idle | DDR D4 | Wi-Fi connected |
|---|---:|---:|---:|---:|
| Both | 23 s | 23.003 s | 11.723 s | 1.07 s |
| Both | 75 s | 0.984 s | 0.972 s | 0.95 s |
| Both | 75 s | 27.845 s | 23.274 s | 1.00 s |
| Multiport only | 75 s | 27.800 s | 20.088 s | 13.63 s |
| Neither | 75 s | 75.004 s | 63.420 s | 1.30 s |

Both controllers reported lost state on each return. USB control requests
succeeded on both devices after each cycle, without a new host error or
SMMU fault. The 13.63 s reconnect followed a short scan that missed the
network and a second scan lasting 9.05 s. The external receiver reported
video after runs 1, 3 and 4 only. It had also lacked video at the greeter
despite the driver reporting a synchronized link. USB recovery and
DisplayPort recovery need separate checks.

The 27.800 s return recorded only the second multiport D+ interrupt
(PDC 54). Disabling primary wake alone therefore did not prevent early
wake with the keyboard attached. Disabling both changed controller power
handling as well. During the full 75 s interval DDR entered D4 three times
and the application processor sleep counter advanced once. The final DDR
entry was 58.10 s after CPU0 entered PSCI. This is consistent with a
periodic transition while Linux is asleep, but does not identify its cause.
All wake changes were temporary.

On battery with only the keyboard attached, a single left Shift press
failed to wake the tablet. A brief power tap woke it at 93.623 s, before
the 200 s deadline. The panel lit, the power key was recorded first
(IRQ 150), and the keyboard line also fired. This illustrates why the
keyboard IRQ alone cannot establish a successful keyboard wake. D4 covered
82.638 s, Wi-Fi returned in 1.26 s and a USB status request succeeded.

On the same boot with the keyboard still attached, both hosts armed, and
no deliberate input, Linux resumed at 297.464 s of a 420 s target. Only
PDC 54 was logged. D4 covered 297.455 s. Temporarily disabling wake on
the multiport controller allowed a full 360.006 s, including 348.271 s
in D4. DDR entered D4 twice, the second time at 297.648 s. Wi-Fi took
1.17 and 1.19 s respectively. The timing suggests an internal transition
near five minutes can coincide with a Linux wake. The controller setting
also changes power handling, so these two runs cannot isolate the source.

### Keyboard attached at boot, USB-C unplugged

Trial T tested the full/high-speed case from
[Qualcomm’s eUSB2 wake proposal](https://lists.openwall.net/linux-kernel/2026/09/13/580)
on the PZ13 during system sleep. The 12 Mbit/s keyboard now armed rising
eD− (PDC 53, IRQ 213) in place of falling eD+. The test kept R’s
empty first port rule. Both USB-C controllers waited for a partner at
boot. R had previously initialized the primary controller with a KVM.
T ran at the greeter. R used a locked desktop. These differences limit
causal comparisons between the two boots.

| T with keyboard on battery | s2idle | DDR D4 | First Wi-Fi scan | Connected |
|---|---:|---:|---:|---:|
| First suspend | 45.004 s | 33.350 s | 0.519 s | 1.18 s |
| Seven-minute timer | 420.006 s | 419.883 s | 0.530 s | 1.48 s |
| No temporary scan helper | 60.004 s | 48.626 s | 9.001 s | 9.82 s |
| Seven-minute repeat | 420.006 s | 410.102 s | 0.512 s | 1.43 s |

The first DDR collapse occurred around counter second 116. On the
seven-minute run DDR entered D4 four times. The last entry came at
297.702 s, but Linux stayed asleep until the deadline. The gauge fell
by 0.30 Wh over 424.538 s including transitions, about **2.54 W** despite
99.97% D4 residency. The USB host reported lost state on each return.
Keyboard status requests and touchpad enumeration succeeded. An 8 MiB
transfer passed after the third run. The Wi-Fi L2 timeout persisted.
The repeat used the same script and boot. DDR re-entered D4 at 297.582 s.
The gauge fell by only 0.03 Wh over 424.606 s, about **0.25 W**. These
gauge readings differ by a factor of ten. Longer runs with repeated
energy readings are needed before predicting overnight drain. Neither
timed seven-minute run tests a physical keyboard wake.

### Checking the Wi-Fi root port before reset

U kept T’s device tree and added two observations to `pcie-qcom.c` on the
WLAN host only. `qcom_pcie_host_pme_turn_off()` writes the ELBI turn-off
request. `qcom_pcie_host_deinit()` asserts PERST before powering down the
PHY. Both observations read the PARF LTSSM field and the same L2 transition
counter exposed by `link_transition_count`, before the respective writes.

On first suspend, the link went from `0x13` (`L123_SEND_EIDLE`) before
the request to `0x11` (L0) at timeout and immediately before PERST.
The counter read zero at both samples. The complete noirq suspend callback
took 13.65 ms and returned zero. This is evidence against a counted L2
transition missed by the poll. It cannot determine whether the endpoint
received the request or returned an acknowledgement. DDR spent 44.980 of
45.006 s in D4. Wi-Fi took 9.71 s to reconnect without the helper.

On the next two cycles both samples showed L0 and zero counted L2
transitions. Both recovered Wi-Fi. The first of these recorded the new
keyboard-port line as the wake source after a request for one Shift press.
The power key and previous D+ line remained at zero interrupts. Linux
returned after 67.074 s, 112.93 s ahead of the backup timer, with 55.416 s
in D4. The line identifies the port, not the exact key. A local Wayland
session subsequently ran 600 Vulkan frames at the native desktop mode
and an 8 MiB Wi-Fi transfer passed.

With that session locked and the keyboard still attached, the next run
lasted 900.004 s. D4 covered 888.043 s (98.67%) across four entries, the
last at 897.658 s. The gauge fell by 0.06 Wh in 904.703 s, about **0.24 W**
including transitions. Wi-Fi returned in 1.42 and 1.21 s respectively
with the temporary scan helper. Both runs reset the host after reported
state loss, and subsequent keyboard USB status requests succeeded.

### Keyboard reattachment and power wake

On U, a 90.006 s battery test with the keyboard detached recorded 89.993 s
in D4. The multiport host reported lost state. On reattachment the keyboard
enumerated again, the touchpad returned and a status transfer passed without
a manual rebind. No host error or SMMU fault appeared. This covers one
unplugged-boot case. Q had a longer sleep and a previously bound primary
host when its first keyboard transfer failed.

After reattachment, another request for Shift was followed by wake on
IRQ 213 after 57.915 s, ahead of the 180 s backup deadline. Neither the
power key nor the previous D+ line recorded an interrupt. The desktop
completed another 600-frame Vulkan run and an 8 MiB transfer. A separate
run set the scheduled wake interval to zero but kept the unmasked
far-future virtual compares. It woke on the power key alone after 68.463 s
with 61.130 s in D4. Wi-Fi reconnected without assistance in 9.70 and
9.68 s, respectively.

### Charging and a failed return

**U failed on the seventh request of its first boot.** Connecting the
charger after the six battery cycles initialized the primary USB host.
The keyboard stayed attached, the user session was locked and the KVM
was absent. The last persisted kernel event was s2idle entry. The next
boot ran Image74. The target was 105 s. The journal cannot establish the actual sleep
duration, reset cause or last completed callback.
The recorder and archive were empty and ramoops again reported ten
uncorrectable header errors. Treat this as a failed return, with the
failure phase unknown. The normal boot order was intact.

On a second U boot with the charger already attached, the devices and
platform PM tests at the greeter completed 3,174 and 3,305 callback
pairs. Both hosts reported retained state. These two diagnostics are
excluded from real sleep totals. The platform test still logged the L2
timeout. The following 20.006 s and 45.004 s sleeps recorded 16.462 s
and 43.315 s in D4. Both controllers reported state loss on both returns.
Keyboard status requests passed after reset. In the second run DDR
re-entered D4 at 27.613 s without waking Linux.

Three 105 s comparisons used the same suspend script and boot. The
second and third used the same locked desktop. During the last charger
reconnection, the supply reported offline for 22 s. The primary USB host
remained active and its root hub kept the same sysfs inode. All three
cycles returned without a host fault. These tests cover reconnecting a
charger to an initialized host. They do not reproduce first initialization
after a battery-only boot.

| Charging from boot | s2idle | DDR D4 | Wi-Fi with scan helper |
|---|---:|---:|---:|
| Greeter | 105.006 s | 99.380 s | 3.49 s |
| Locked session | 105.004 s | 93.670 s | 0.99 s |
| After charger reattachment | 105.006 s | 92.371 s | 1.20 s |

A platform diagnostic on the same boot traced ten selected work functions.
`dwc3_qcom_retry_probe` ran 0.623 s after `dpm_suspend_noirq` ended and
before `dpm_resume_noirq` started. The mux watcher ran outside this window.
The driver core blocks probing during this transition. See `dpm_prepare()`
in `drivers/base/power/main.c` and `really_probe()` in `drivers/base/dd.c`.
The worker calling `driver_attach()` does not prove the driver accessed
hardware. The trace shows no causal link to the earlier reset.

### Resets after late USB host registration

**Suspend is unsafe for daily use.** In three controlled trials the tablet
restarted on the first sleep request after a charger brought up the primary
USB host (`a600000.usb`) following battery sleep. The keyboard stayed attached.
Each restart returned to Image74 and required ext4 journal recovery. The
charger was already present on the comparison boot, which completed five
real sleeps, including one after a charger reconnect without host registration.

V changed only the USB probe retry queue from U, apart from the build suffix.
It used `system_freezable_wq` for both retry sites. On one platform diagnostic
and seven completed battery sleeps, the retry ran before `dpm_prepare` and
after `dpm_complete`, never between them. The two V failures below show that
changing the queue was insufficient. Neither failure left a trace of worker
execution during the transition.

| Trial | Prior battery sleeps on this boot | Time from primary host registration to request | First request with charger | Last recorded stage |
|---|---:|---:|---|---|
| U, locked desktop | 6 | 33.09 s | 105 s target | Kernel s2idle entry |
| V, greeter | 6 | 25.59 s | 105 s target | Kernel s2idle entry |
| V, greeter | 1 | 19.86 s | Devices diagnostic | Userspace suspend request |

The last V boot completed 45.004 s on battery with 33.679 s in D4.
For the next request the runner checked `pm_test=devices` twice and left
the virtual timer override off. In the pinned `kernel/power/suspend.c`,
`TEST_DEVICES` returns via `Recover_platform` after `dpm_suspend_start()`.
This [diagnostic](https://docs.kernel.org/power/basic-pm-debugging.html)
skips late and noirq suspend, PCIe turn-off in noirq and the s2idle loop.
Investigate ordinary device suspend and resume first. No surviving kernel
trace establishes the last callback or a shared cause for the three resets.

Across 151 retained boot journals, five showed a PM exit, then the first
recorded xHCI registration at `0xa600000`, then another sleep request.
None recorded a return from that request. The two earlier cases ran Image74
and reported DisplayPort ownership of the USB3 PHY. The next requests came
32.92 s and about 49 hours after registration. Both following boots logged
ext4 recovery. The older case also brought up `a800000.usb`. These were
uncontrolled observations. They weaken a short timing-window explanation
and give no assurance that simply waiting or switching ports is safe.

Across T, U and V, 22 of 24 real sleep requests returned with measured DDR
D4 residency and passed the timer restoration checks. Four PM diagnostics
completed and one restarted the machine. These diagnostics are excluded
from the 24. All three recovery boots had empty pstore and archive directories.
Keep the fallback available, block unattended sleep during validation and
obtain a reset-resistant record of PM progress before repeating this sequence.
The primary USB host, Wi-Fi endpoint and keyboard controller suspended in
that order and resumed in reverse in U's successful charging controls.
A recorder that relies on those paths can lose the event being investigated.

### Checking the recorder before another USB experiment

Image74 exposed the debug UART child at `894000.serial` in the live device
tree with status `okay`, but its parent `geniqup@8c0000` was disabled.
There was no platform device for the child. Trial W enabled the parent
`qupv3_2` and kept the normal display console. Both W boots registered
`/dev/ttyMSM0` through `qcom_geni_serial`. GPIO86 and GPIO87 used function
1, matching `qup2_se5` in the pinned pin controller. The UART was runtime
suspended when idle. There was no serial getty or active serial console.
A physical receiver and access to the pins remain unverified.

W also sampled the reserved ramoops headers immediately before
`persistent_ram_init_ecc()`. A fixed pmsg test string was checked in the
mapped region without logging its contents. Image74 to W and W to W both
produced 17 unrecognized signatures (15 records, console and pmsg).
None were zero or all ones. On the second test a readback confirmed both
valid signature and marker before reboot. The next kernel found neither
before ECC or userspace archival. The loss occurred between those checks.
This rules out the archive as the sole explanation and leaves firmware,
the loader and early kernel handling to distinguish. No forced crash was used.

A separate, nonvolatile UEFI progress record matched the phase and
sequence number of an October 22 test at the end of process thaw. It
survived multiple restarts and predates the December tests. The RAM
recorder and this record have separate storage and failure modes. The old
recorder also drove a watchdog and could restart the board. It was left
inactive. A future firmware test should limit writes to a single small
record, keep raw logs out of firmware and measure the added latency.

W added an experimental check in the Qualcomm DWC3 driver. A Type-C
controller binding after a previous DWC3 PM completion, or during suspend,
is flagged at probe. Its next prepare callback refuses sleep with
`-EBUSY`. The guard passed a mock test. It has not been exercised on a
live late bind. A separate check in the test runner rejects unexpected
host histories before the sleep inhibitor is released.

### Charging with the primary host bound before sleep

The second W boot had the keyboard and charger attached from startup.
A devices diagnostic completed 3,190 callback pairs. Both hosts retained
state. The three real cycles below lost state on both hosts. Both recovered
and the PCIe L2 timeout persisted. The temporary Wi-Fi scan helper was
active. An 8 MiB transfer verified after the series.

| W at greeter | DDR D4 | Wi-Fi connected after PM exit |
|---:|---:|---:|
| 20.006 s | 19.989 s | 1.28 s |
| 45.006 s | 34.840 s | 1.35 s |
| 105.006 s | 93.269 s | 1.29 s |

Trial X kept the W kernel, initramfs and modules and added only
`qcom,select-utmi-as-pipe-clk` to `usb_1_ss0`. This selects a USB 2 clock
and bypasses the initial Type-C detection wait in the glue driver. It
can cost SuperSpeed on that port. With no USB-C partner the primary host
registered at 0.891 s, ahead of the keyboard host at 0.998 s. The keyboard
moved from bus 1 to bus 3. The devices diagnostic completed 3,186 callback
pairs. A 45.006 s battery sleep recorded 33.387 s in D4, followed by
successful keyboard status and touchpad enumeration checks.

Connecting the charger to the original port left all four root hub sysfs
inodes unchanged. No new xHCI registration was recorded. The next two
sleeps returned after 45.004 s and 105.006 s with 36.976 s and 92.819 s
in D4. Assisted Wi-Fi returned in 1.19 s and 1.43 s respectively. An 8 MiB
transfer after the first return verified. This is one battery boot with
one charger insertion. It avoids the late probe associated with the resets.

The regular suspend callback order changed from primary, Wi-Fi endpoint,
keyboard on W to keyboard, primary, Wi-Fi endpoint on X. Resume reversed
each order. In all four W traces the keyboard controller's callbacks
released and reacquired the four shared USB AXI clocks. In all four X traces
the primary controller did that work. Neither run shows evidence of a
missing shared clock transition. This comparison changes probe time, clock
source and callback order together. It cannot isolate one as the cause.

### First sleep request on battery with a delayed primary host

Trial Y used W's device tree and retained normal USB 3 clock selection.
When the primary PHY still had no partner report at 45 seconds, Y allowed
the host to start in the initial USB 3 plus DisplayPort mode. The keyboard
controller registered at 0.537 s and the primary at 45.955 s. No previous
sleep had occurred, so the W guard allowed the request.

With the keyboard attached and the charger and KVM unplugged, the greeter
runner checked `pm_test=devices` twice. The experimental timer override
was off. The final journal event was `PM: suspend entry (s2idle)` at
95.538 s. The machine restarted into Image74 and ext4 replayed its journal.
Both pstore locations were empty. This entry message precedes the devices
test. It establishes neither deep sleep nor the callback that failed.
The observed restart required neither charger insertion nor a previous
deep sleep. A common cause with U and V remains unproven.

### USB registration timing across boots

Use `_SOURCE_MONOTONIC_TIMESTAMP` on the kernel records. On X, the journal
collected both early host registrations around four seconds after startup.
The kernel recorded both before one second. Compare the physical addresses
`0xa600000` (primary) and `0xa400000` (keyboard controller) regardless of
USB bus number. Of 153 retained histories with kernel version records, 68
had both controllers registered before the first sleep request.

| First primary registration relative to keyboard controller | First PM exit recorded | No exit recorded |
|---|---:|---:|
| More than 5 s later | 2 | 9 |
| All other orders and intervals | 55 | 2 |

The following boot logged ext4 recovery in all 11 missing-exit cases.
Using three or eight seconds gives the same groups. Restricting the
comparison to Images 84 and 85 gives 8 missing exits in 9 delayed boots
and 1 in 29 other boots. Among boots reporting DisplayPort ownership of
the PHY before the first registration, the counts were 8 in 10 and 1 in
23 respectively. Replacing the first registration with the last before
the request changes the overall counts to 10 in 23 and 1 in 45.

Boot IDs also matched 33 of these histories to archived October tests.
All seven delayed starts in that subset ended with the firmware recorder
at `dpm_suspend begin`. Of the other 26, 25 recorded a PM exit. The
remaining failure had a second primary registration at 47.131 s after
the first at 25.411 s. Ten successful boots also had a final registration
more than five seconds after the keyboard controller. The phase marker
identifies regular device suspend as the next place to instrument on
those October builds. It does not name the failed callback or locate
the December failures.

These are retrospective groups chosen after seeing the failures.
They mix diagnostics and real sleep, different kernels, peripherals
and wireless settings. The interval is a useful warning sign. It provides
no safe cutoff or evidence that forcing an early USB 3 start is safe.
The private runner now rejects the delayed pattern and repeated primary
registrations. Offline replay rejected the U, V and Y failures and admitted
the W and X controls. This check cannot prevent a plug after preflight.
Keep Y out of normal use. Capture progress independently before attempting
another failing sequence on a writable system.

### Losses outside the two-controller comparison

The 68-boot comparison excludes requests made before any recorded primary
host registration. In the same sample, 14 further histories had a request
in this state. Eight had a PM exit and six did not. The following boot
logged ext4 recovery in all six cases. Some missing exits had only a
userspace request recorded.

After that sample, an Image74 journal ended without a sleep request or
orderly shutdown after an inhibitor had blocked idle suspend. The next
Image74 boot logged ext4 recovery. With just the keyboard controller
registered and Wi-Fi wake disabled, the login screen then requested sleep
at 20:08:08 UTC. The journal ended at s2idle entry. The following Image74
boot logged ext4 recovery again. There was no pstore record. The PMIC
event log contained five recent PS_HOLD hard resets without timestamps.
These records cannot establish which component failed. Late primary host
registration cannot account for every lost return on this machine.

### Single checkpoint in a virtual machine

Private build Z uses W's device tree and adds a checkpoint that is off by
default. It can record one successful callback in regular, synchronous
device suspend during a devices-only test. The three board targets are the
primary USB controller, Wi-Fi endpoint and keyboard USB controller.
In eight W and X traces all three finished before the first regular suspend
callback for QSEECOM, SCM or the EFI variable platform device. This ordering
does not guarantee firmware calls remain available.

The ARM64 virtual machine used a separate virtual device and disposable
UEFI storage. Its Qualcomm ADSP startup hook was disabled because that
hardware was absent. Two devices tests on one boot produced one verified
12-byte marker. Two more boots read the original marker and refused to
overwrite it. A RAM-only test boot rejected a disk root argument and an
incorrect target in separate checks. It returned from a dry devices test.
These VM checks establish neither physical reset retention nor a working
PZ13 suspend cycle. A matching marker would prove the selected callback
returned. A missing marker could also indicate a failed firmware write.

**Hardware attempt, inconclusive.** A one-time entry selected Z with
a RAM-only initramfs and the keyboard controller checkpoint. The saved
Image74 journal ends with an orderly shutdown. The next retained journal
is Image74 again, with no ext4 recovery reported. The new marker was absent
from efivarfs and pstore was empty. There is no independent confirmation
that Z reached its init process or that a suspend request ran. This attempt
is excluded from both success and reset counts. The test files were
moved out of the loader path after the attempt. Establish a visible
preflight result on a boot with suspend and firmware writes disabled
before relying on the checkpoint.

**Observed RAM boot.** A separate entry used the same Z kernel and device
tree with a screen report in place of the suspend request. The observer
saw a green pass after 60 seconds. The charger, both expected USB hosts,
radio, ADSP channels and timing checks passed. The EFI variable filesystem
was mounted read-only and the diagnostic marker was disabled. Image74
returned automatically with its loader hash and boot order unchanged.
This confirms that the RAM environment can reach the checks on this
tablet. It cannot establish what happened on the previous attempt.

**Observed devices test.** A separate RAM boot used `pm_test=devices`,
disabled asynchronous PM and printed the keyboard checkpoint without
writing a firmware variable. The first result went unobserved. On a
repeat with a two-minute display hold, a photograph confirmed that the
request returned and the kernel recorded one success and zero failures.
The screen repeated the same result four times.

| Measured during the repeat | Result |
|---|---|
| Keyboard controller at `0xa400000` | One registration at 0.561 s, one successful regular suspend callback |
| Primary controller at `0xa600000` | One registration at 1.529 s, one successful regular suspend callback |
| Wi-Fi endpoint at `0004:01:00.0` | One successful regular suspend callback |
| Machine suspend trace events | Zero, as expected for the devices test |

External power was present, the battery reported 81% and both expected
ADSP channels were visible before the request. The primary host followed
the keyboard host by 0.968 s. This gives a working early-registration
control with the internal filesystems unmounted. The test did not exercise
late host registration, deep idle, wake sources or Wi-Fi reassociation.

### Delayed USB startup before the first suspend

The same Z kernel and device tree booted in RAM on battery with the
keyboard attached. Before connecting the charger, the primary controller
was unbound. The kernel's deferred-probe list gave the reason as no
Type-C partner report. The keyboard controller registered at 0.952 s.
The screen prompted for the charger at 62.09 s. One-second polling first
saw both USB power and a port 0 partner at 68.18 s. The primary host
registered once at 68.642 s, 67.690 s after the keyboard controller.
Polling does not establish the exact arrival time of either event.

The driver reported `late=0 utmi=0 wake=1`. The experimental guard
checks for a previous PM completion or a transition in progress. It
cannot catch this timing on a first request. The separate validation
runner would reject the measured gap. This boot made no sleep request.
It demonstrates that a real partner report can produce the delay with
normal clock selection, without Y's forced timeout or a previous sleep.

**Devices-only comparison.** A separate RAM boot repeated the insertion
with the keyboard attached and the KVM disconnected. A photograph at
the final 15-second countdown showed one keyboard registration at about
0.61 s and one primary registration at about 75.8 s. The first sample
with power and a partner was at 75.81 s. The same three driver flags
were present. Reaching this screen required synchronous PM, a verified
`devices` test level, a disabled diagnostic firmware write and no mounted
internal filesystems. The script scheduled final checks and the request
after the countdown.

Image74 started early. About 186 s separated the last shutdown journal
entry from the recovery kernel's estimated start, using synchronized
wall time minus boot uptime. The first power sample, two 15 s waits
and the 120 s result hold alone require at least 225.81 s, even if
the request is skipped. No result screen or callback trace was captured.
This is an interrupted diagnostic. The photographs cannot establish
whether the request reached a specific callback or even passed the last
checks. Both pstore locations were empty and the recovery boot showed
no filesystem replay. The test files were moved out of the loader path.

The countdown photograph also showed forced `sync_state()` for clocks
and interconnects at about 11.2 s while both Type-C hosts were waiting.
Among the 68 earlier two-host histories, the first primary registration
preceded the recorded GCC timeout in 66, followed it in Y and lacked a
matching timeout in one. Of the nine delayed starts that preceded this
timeout, seven lacked a PM exit and two returned. Starting after forced
clock synchronization is therefore unnecessary for the historical
pattern.

In all eight W and X control traces, both root hubs of the primary
controller suspended before its xHCI device, followed by the DWC3 parent.
The first of those hubs was `usb4` on W and `usb2` on X. A diagnostic
that stops at the parent would already have run all three child callbacks.
Do not repeat this delayed case on a writable installation.

**Stopping before the primary USB branch.** Private trial AA uses W's
driver changes and the same device tree as Z. It omits Z's firmware
checkpoint. The test selects synchronous `pm_test=devices` in a RAM
boot. It checks for the primary controller at prepare time, then follows
each device's parents during regular suspend. On the first match under
`a600000.usb`, it returns `-ECANCELED` before the runtime PM barrier.
This lets the ordinary PM error path resume earlier devices. All prepare
callbacks can still run. A successful cutoff says nothing about later
USB callbacks or entry into low power.

In an ARM64 VM with a virtual xHCI controller, the first match was a
hub endpoint named `ep_00`. The trace showed two earlier callbacks,
zero regular suspend callbacks in the selected branch and completed
resume and complete phases. With the cutoff disabled the same VM ran
three branch callbacks. The test also rejected a missing controller,
asynchronous mode and an unexpected command-line option.

On the PZ13 the keyboard controller registered at 0.641 s and the
primary controller at 69.667 s, each once. The first sample showing
power and a port 0 partner was at 69.74 s. The driver again reported
`late=0 utmi=0 wake=1`. The photographed result showed `CUT 07 PASS`
with one earlier regular suspend callback and a deliberate stop at
`ep_00`. The primary branch, keyboard controller and Wi-Fi suspend counts
were all zero. The kernel returned through resume and completion with
no sleep loop and no taint.

This establishes one clean unwind after delayed registration. It leaves
the earlier reset unexplained. The first regular callback in the primary
branch in the eight saved controls belonged to a root hub.

**First root hub.** Trial AB checks for two root hubs under the primary
controller. It lets the first hub suspend and cancels before the second
hub's runtime PM barrier. This excludes the xHCI platform and DWC3
system suspend callbacks. The trace checks which hub ran and whether
that same hub resumed. Separate log records count successful returns
from `xhci_bus_suspend()` and `xhci_bus_resume()` during the transition.

The distinction matters because [USB autosuspend](https://docs.kernel.org/driver-api/usb/power-management.html)
can leave a hub suspended while the tablet is awake. In the pinned
kernel, `drivers/usb/core/driver.c` calls `choose_wakeup()` before
`usb_suspend_both()`. A change in wake settings can cause a runtime
resume first. A hub that stays suspended can skip the bus suspend call.
In the VM the initially suspended hub resumed once before the cutoff
and once during recovery. Forcing the hub active in the VM removed the
first resume. Both runs recorded one bus suspend and no bus operations
on the second hub. The hardware test leaves runtime power policy alone.

The PZ13 returned a green `HUB 07 PASS` on one RAM boot. The keyboard
and primary controllers registered at 0.611 s and 68.610 s respectively.
The first sample with a charger and port 0 partner was at 68.77 s.
The primary driver reported `late=0 utmi=0 wake=1`.

| Observation | Result |
|---|---|
| First primary hub | `usb4`, reported 10,000 Mbit/s, initially suspended |
| Successful xHCI operations on that hub | One resume and one suspend before cancellation, one resume afterward |
| Stop point | Before `usb3`, zero successful bus operations recorded on that hub |
| Regular device suspend | Two callbacks overall, one on the primary branch |
| Recovery | One matching hub resume callback, no sleep loop, no kernel taint |

The bus operations confirm that Linux exercised the first hub's driver.
The reported speed describes the root hub. This test measured no data
transfer over that port. It leaves the previous restart unexplained.

**Both root hubs.** Trial AC identifies the common parent of the two
primary root hubs during preparation. The intended stop is before the
xHCI platform device's runtime PM barrier, after both hub callbacks.
The enclosing DWC3 device has a separate fallback stop.
In all eight W and X controls, the two hubs resumed in reverse suspend
order after xHCI resumed. AC checks for that same reverse order when
the platform callback is excluded. It checks the bus operations and
the device callbacks separately.

The virtual controller passed with both hubs initially suspended and
again with both forced active. Only the first run had two extra bus
resumes before the cutoff. Both runs suspended the faster hub first
and resumed it last. The PZ13 test leaves the runtime policy unchanged.

The PZ13 returned `PAIR 07 CHECK TRACE PARENT HUB BUS`. The keyboard
host appeared at 0.523 s and the primary host at 65.542 s. Power and
partner appeared at 65.68 s. The screen reported two suspend callbacks
overall and showed only `usb4` on the primary branch, both going down
and coming back. The cancellation named `a600000.usb`, the fallback,
instead of the expected xHCI child. The request returned with no sleep
loop or kernel taint. This leaves the two-hub result inconclusive.

The original display read two hub names from the suspend summary. With
one name missing it used the label `Before` as the second name and
filtered out that hub's bus records. The three first-column counts for
`usb4` were each one. The second-column zeros tell us nothing about
`usb3`. This parsing error cannot explain the stop name, which came
from the kernel and matched `last_failed_dev`. The RAM trace
did not survive the restart.

The revised private checker uses the preparation records to identify
both hubs and prints their callback positions alongside the controller
and its parent. In QEMU, omitting one hub's suspend and resume records
still showed both buses operating. Omitting its preparation record
produced an explicit unknown result. Both incomplete traces failed the
check as intended. Image74 returned with the original loader and boot
order. An 8 MiB transfer over Wi-Fi passed
its checksum on that recovery boot. This trial did not test wake or
battery drain.

### USB parent and child order after delayed registration

Linux normally suspends a child before its
parent, as described in the [device PM ordering guarantees](https://docs.kernel.org/driver-api/pm/devices.html#call-sequence-guarantees).
In the pinned tree, a deferred probe retry in `drivers/base/dd.c` calls
`device_pm_move_to_tail()`. The helper in `drivers/base/core.c` also
moves registered descendants and dependent consumers. A delayed probe
alone therefore does not demonstrate a parent overtaking its children.

Trial AD records the positions of DWC3, xHCI, the 480 Mbit/s hub and the
SuperSpeed hub twice. The first snapshot uses the device list after
probing is blocked. The second uses the prepared list immediately before
the diagnostic returns `-ECANCELED`. Both snapshots locate each parent
by device identity. Independent trace records check preparation and
completion order. The diagnostic rejects any entry into regular device
suspend. The four direct-complete flags show which devices were eligible
to skip work at the end of preparation. They cannot establish which
callbacks a full suspend would have skipped.

On the PZ13, AD reported `CHECK ORDER` after the primary controller
registered at 69.699 s. The first positive power and partner samples
were at 70.01 s. All 1,198 preparation calls had matching completions.
The expected cancellation returned −125, with zero later callbacks,
zero direct-complete flags on the four devices and no kernel taint.

| Device | Before preparation | After preparation | Position among these four in reverse traversal |
|---|---:|---:|---:|
| DWC3 parent `a600000.usb` | 1190 | 1190 | 2 |
| xHCI child `xhci-hcd.4.auto` | 1183 | 1183 | 4 |
| USB 2 root hub `usb3` | 1186 | 1186 | 3 |
| SuperSpeed root hub `usb4` | 1192 | 1192 | 1 |

The parent followed its child in **both** lists. This accounts for the
two failed order checks. In synchronous suspend, the PM core walks the
prepared list backward. This order predicts exactly the fallback seen
in AC, after `usb4` and before `usb3` or xHCI. AD stopped before that
walk. The result does not identify the cause of the earlier resets.

**A reproducible race.** The PZ13 Type-C retry worker calls
`driver_attach()` directly while DWC3 can still be on the deferred
probe list. In `device_add()`, xHCI joins the PM list before its probe
but only joins its parent's child list after probing. The platform
xHCI probe adds the USB 2 bus before the shared SuperSpeed bus. A
successful intervening bind can wake the deferred worker, which moves
DWC3 before taking the device lock for the retry. At that instant the
child walk can miss xHCI.

In disposable ARM64 VMs, four synthetic platform devices reproduced
the exact inversion. The host probe registered two children in sequence,
with either a 300 ms pause or no added delay. The guest used AD's
preparation cutoff. The queued control used a separate successful bind
to trigger the normal deferred worker.

| Retry mechanism | Added delay | Observed preparation order |
|---|---:|---|
| Direct attach | 300 ms | Host, first child, parent, second child |
| Deferred worker | 300 ms | Parent, host, first child, second child |
| Direct attach | None | Host, first child, parent, second child |
| Deferred worker | None | Parent, host, first child, second child |

These runs demonstrate a possible mechanism. The physical run did
not record the thread responsible for the move. Image74 returned with
its original loader, boot order and observation slot. A checksummed
8 MiB Wi-Fi transfer passed on that recovery boot.

### Retrying a deferred USB controller

Trial AE keeps AD's preparation cutoff, charger sequence and timer
intervals. The [Linux driver model](https://docs.kernel.org/driver-api/driver-model/driver.html)
allows a driver waiting for a resource to defer its probe. In AE the
timer requests a retry only for Qualcomm DWC3 devices already on a
deferred list. A private driver-core helper takes the device lock and
the deferred-list mutex, moves the unbound device to the active list,
then queues the existing worker after releasing the locks. A successful
bind can still trigger other pending probes through the normal core path.

The check requires exactly one primary bind on the deferred worker.
That identifies the thread performing the bind. It does not identify
which event queued it. The same list snapshots and trace checks as AD
must agree on the order before any further suspend testing.

In four fresh VMs, the synthetic parent deferred again on a targeted
retry while a second pending device's probe count stayed unchanged.
The next probe made the parent eligible to bind. Direct attach put the
parent between the children with a 300 ms gap and after both children
without the added delay. AE's targeted retry placed the parent first
in both cases. The worker marker matched the path in all four runs.
The six separate preparation controls also passed, including rejection
of an incomplete list snapshot.

**Tablet result, December 18.** One delayed-start run with the queued
retry put DWC3 ahead of xHCI and both root hubs. Each row gives the
positions shared by the initial and prepared lists on that boot. The
trace agreed with both snapshots.

| Retry | DWC3 start | DWC3 | xHCI | usb3 | usb4 | Failed order checks |
|---|---:|---:|---:|---:|---:|---:|
| AD direct | 69.699 s | 1190 | 1183 | 1186 | 1192 | 2 |
| AE queued | 68.646 s | 1183 | 1184 | 1187 | 1192 | 0 |

AE recorded one worker bind. Both runs deliberately returned
`-ECANCELED` (−125) after preparation, unwound all 1,198 devices and
ran zero regular suspend callbacks. The similar boot ages make this a
useful comparison, but a single pair cannot rule out timing effects.

Image74 returned automatically. The original loader and boot order
matched, the one-shot selection cleared and the observation slot was
restored from verified files. Both USB hosts and all four root hubs
enumerated. An 8 MiB Wi-Fi transfer passed its checksum on this fresh
boot. These checks cover recovery after reboot only.

### Two root hubs after queued retry

The corrected list predicts synchronous suspend in the order `usb4`,
`usb3`, xHCI, DWC3. Trial AF tests the first two steps. It retains
AE's delayed charger connection and worker check. The kernel requires
both lists to agree on all four positions, with parents first and the
480 Mbit/s hub ahead of the SuperSpeed hub. It rejects any of the four
devices marked for [direct completion](https://docs.kernel.org/driver-api/pm/devices.html#entering-system-suspend)
after preparation, since that can skip suspend and resume callbacks.
It cancels at xHCI before the runtime PM barrier and retains a second
stop at DWC3.

The diagnostic identifies each hub by sysfs path and speed before
requesting suspend. These identities select the xHCI bus records even
if a callback is missing. A pass requires matching preparation positions
in the trace, both successful hub callbacks and bus operations in each
direction, reverse resume order and no sleep loop.

In a standalone test with simulated devices, the kernel check accepted
only the expected order out of 24 permutations. It rejected AD's actual
positions and accepted AE's. The trace and bus parsers passed 256 checks
using modified excerpts from eight archived traces and synthetic bus
records. These tests exercise the diagnostic itself.

Ten ARM64 VM checks passed. The virtual controller stopped after both
hubs with each bus initially active or runtime-suspended. Only the
runtime-suspended case needed a preliminary resume on each bus. A
missing controller and unexpected boot argument skipped the request.
The kernel rejected asynchronous, unarmed and renumbered cases before
regular callbacks. Removing one hub's callback records still showed
both buses operating. Removing a bus record or a position snapshot
also failed the corresponding check. The VM's PCI controller combines
the two controller roles that are separate on the tablet.

**Tablet result, December 18.** One RAM-only run returned `DUO 07 PASS`.
The keyboard host appeared at 0.626 s and the primary host at 68.678 s.
The primary bind ran on the deferred worker. The four positions matched
AE exactly (1183, 1184, 1187, 1192). Of three regular suspend callbacks
overall, two belonged to the primary USB branch.

| Stage | Observed on the primary branch |
|---|---|
| Before the request | Both root hubs runtime-suspended |
| Before the stop | Each bus resumed once. The hubs suspended in order `usb4`, `usb3`, one bus suspend each. |
| Stop | Expected −125 before `xhci-hcd.4.auto`, with no sleep loop |
| Unwind | `usb3` then `usb4`, one successful bus resume each, zero kernel taint |

This reproduces parent-first preparation on a second queued-retry boot
and shows that both hubs can recover after delayed registration. The
test ended before either controller's system suspend callback. It does
not establish whether the ordering change prevents the earlier resets.

Image74 returned automatically with its original loader and boot order.
The one-shot selection cleared, and all files in the restored observation
slot passed their checksums. All four root hubs enumerated and an 8 MiB
Wi-Fi transfer passed its checksum on the recovery boot.

### xHCI suspend and restore before DWC3

Trial AG keeps the delayed charger sequence, queued retry and both
order checks. It cancels immediately after the primary xHCI device
finishes synchronous suspend. Linux keeps that device on the resume
list. The reported −125 and xHCI device name mark the deliberate
cancellation. A separate guard stops DWC3 if the child disappears.

The platform driver can skip work when a sideband instance is active.
The core can also return success after reinitializing a controller that
failed to restore. AG checks the actual save and restore paths alongside
the callbacks, using results already available in the driver.

| Display | Required for a clean PZ13 restore |
|---|---|
| Save | Both the save handshake result and error flag are zero |
| Lost | The existing platform retention check found no state loss |
| Forced | The platform passed no power-loss indication to the core |
| Reset | The core did not reinitialize the host |
| Run | The restart handshake succeeded. A reset skips this check and leaves −115. |
| RC | The core resume routine returned zero |

The virtual PCI controller lacks the PZ13 platform retention check.
[QEMU 8.2.2 sets the restore error bit](https://github.com/qemu/qemu/blob/v8.2.2/hw/usb/hcd-xhci.c#L2784-L2790)
when the driver requests a restore. This provides a negative control
for distinguishing reinitialization from successful state restoration.

All twelve ARM64 VM cases produced the expected classifications. With
the virtual hubs initially active or runtime-suspended, both hub
operations and the host callback succeeded. Linux logged a restore
error and reinitialized xHCI. Both runs correctly reported
`CHECK CORE` with `Reset 1`, `Run -115` and `RC 0`. The PCI model
cannot validate retention on the physical controller. Separately,
the BusyBox parser accepted a synthetic clean platform restore and
rejected ten altered records.

**Tablet result, December 18.** The PZ13 reported `HOST 07 PASS` on
one RAM-only boot. The primary host registered at 69.634 s through
the deferred worker. The four preparation positions again matched
AE and AF (1183, 1184, 1187, 1192). Three of the four regular suspend
callbacks were on the primary branch.

| Observation | Recorded result |
|---|---|
| Suspend | `usb4`, `usb3`, `xhci-hcd.4.auto`, then deliberate cancellation |
| Controller | Save 0/0, Lost 0, Forced 0, Reset 0, Run 0, RC 0 |
| Resume | `xhci-hcd.4.auto`, `usb3`, `usb4` |
| Both buses | Initially runtime-suspended, one preliminary resume, one suspend and one subsequent resume each |
| System | Expected −125, zero sleep loops, zero kernel taint |

The controller saved state and restarted without reinitialization
while its DWC3 parent stayed out of system suspend. This isolates the
next test to the primary DWC3 callback and its unwind. Keep the
controller measurements and stop immediately after DWC3 to check
whether the parent's power transition changes retention. This run
did not exercise sleep, SMMU recovery after power collapse or external
USB data transfer.

Image74 returned automatically, with the original loader and boot
order intact and no pending one-shot boot. The restored observation
slot passed all checksums. On this recovery boot the primary host
registered first and owned `usb1` and `usb2`. The keyboard host owned
`usb3` and `usb4`. Each had 480 and 10,000 Mbit/s root hubs. This
reversal illustrates why the controller path matters when comparing
boots. A checksummed 8 MiB Wi-Fi transfer passed after reboot.

### Primary DWC3 suspend and restore

Trial AH moves the cancellation one callback beyond AG. Both snapshots
must put the primary DWC3 parent immediately before its xHCI child.
During synchronous suspend the driver core must finish suspending xHCI
before it can call the parent. The test cancels after the parent returns,
leaving both controllers and both hubs on the resume list. It checks
that all four resume in reverse order before device completion.

The Qualcomm driver can warn about an interconnect error and still
return success. AH records both interconnect results and the number of
clocks passed to the disable and enable routines. These counts show
which driver path ran. They cannot show whether a shared clock physically
stopped. The test also checks the PHY's L2 indication, host wake policy,
full reinitialization flag and DWC3 core resume result. It retains AG's
independent checks for xHCI state loss and reset.

The standalone kernel guard accepted one of 24 device orders and
rejected an intervening device between parent and child. Of eight
modified trace excerpts, four had adjacent controllers and four did
not. The trace and log checks produced the expected verdicts in 200
cases including failed interconnect calls and a missing parent resume.

The same twelve ARM64 VM checks used for AG produced the expected
verdicts with AH. In particular, the emulated controller reset with
both initial hub states and the diagnostic flagged it both times.
The VM has no Qualcomm parent, so these runs only exercise the shared
parts of the test. Separate BusyBox checks used synthetic DWC3 records.

**Tablet result, December 18.** One RAM-only boot reported
`PARENT 07 PASS`. The keyboard host appeared at 0.654 s and the
primary host at 69.606 s through the deferred worker. The preparation
positions matched AE through AG (1183, 1184, 1187, 1192). Four of
five regular suspend callbacks belonged to the primary USB branch.

| Stage | Observation |
|---|---|
| Suspend | `usb4`, `usb3`, `xhci-hcd.4.auto`, `a600000.usb` |
| Stop | Expected −125 after DWC3, zero sleep loops |
| Resume | `a600000.usb`, `xhci-hcd.4.auto`, `usb3`, `usb4` |
| DWC3 | 11 clocks each way, both interconnect results zero, L2 indicated, wake enabled, full reinitialization disabled, core resume returned zero |
| xHCI | Save 0/0, Lost 0, Forced 0, Reset 0, Run 0, RC 0 |
| Both buses | Initially runtime-suspended, one preliminary resume, one suspend and one subsequent resume each |
| Diagnostics | Zero matches for the selected fault messages, zero kernel taint |

Adding the primary DWC3 callback preserved the clean xHCI restore seen
in AG. This narrows the next comparison to a complete synchronous
devices-only test with the same delayed charger connection and queued
retry. AH did not exercise later devices, platform power collapse,
external USB traffic or wake from sleep. The earlier resets remain
unexplained.

Image74 returned automatically. Its loader and boot order were
unchanged, the one-shot selection cleared and the restored observation
slot passed all checksums. The recovery boot enumerated both pairs of
root hubs, the keyboard and the touchpad. An 8 MiB transfer over Wi-Fi
passed its checksum on Image74.

### Complete devices test after queued retry

Trial AI keeps AH's charger sequence, queued retry and order checks.
After xHCI and its parent suspend, Linux continues through the remaining
regular device callbacks. The expected result changes from a deliberate
cancellation to one successful `pm_test=devices` request with no failed
steps. An additional guard prevents entry into the suspend-to-idle loop
even if the test setting changes.

The kernel reports how many iterations of the five-second device test
delay finished. A pending wake event can shorten the delay. A clean
result requires all five iterations, complete trace data, no late or
noirq suspend and no sleep loop. The diagnostic also checks the keyboard
USB device, its DWC3 host and the Wi-Fi PCI endpoint in both directions.
Both xHCI controllers must save and restore without a reset.

The eight archived W and X traces each had 303 regular suspend callbacks
and 299 regular resume callbacks. The diagnostic checks each regular
callback against its own return and checks the target devices in both
directions. It does not require the two totals to match. The standalone
guard checks and 275 trace and log cases passed, including simulated
loss of either controller's state.

All 14 ARM64 VM cases produced the expected verdicts. With the hubs
initially active or runtime-suspended, the VM completed 57 suspend and
57 resume callbacks, waited all five iterations and recorded one PM
success. The diagnostic still flagged the emulated xHCI reset. It
also rejected a wait record edited to show two iterations and a log
with the wait record removed.

**Tablet result, December 18.** One RAM-only boot reported
`SWEEP 07 PASS`. The keyboard host registered at 0.669 s and the
primary host at 76.807 s. The latter used the deferred worker.
The first sample showing charger power and a port 0 partner was at
77.10 s. Preparation positions again matched AE through AH
(1183, 1184, 1187, 1192).

| Measurement | Result |
|---|---|
| Preparation and completion | 1,198 devices each |
| Regular callbacks | 289 suspend, 285 resume. Each recorded callback returned zero. |
| Primary USB | Both hubs, xHCI and DWC3 suspended once and resumed in reverse order. Both buses were initially runtime-suspended. |
| Keyboard host, keyboard USB device and Wi-Fi endpoint | One suspend and one resume each |
| Primary DWC3 | 11 clocks each way, interconnect results 0/0, L2 indicated, wake enabled, full reinitialization disabled, core resume returned zero |
| Both xHCI controllers | Save 0/0, Lost 0, Forced 0, Reset 0, Run 0, RC 0 |
| PM result | One success, zero failures, all five waits completed, zero sleep loops |
| Diagnostics | Zero selected fault messages and zero kernel taint |

The earlier interrupted RAM comparison had a similarly late primary
registration (about 75.8 s). This successful run shows that a delay
of that length alone does not force a restart. Queued retry restored
the expected order and the complete regular device test returned once.
The previous run had no final trace, so the cause of that interruption
remains unconfirmed.

Image74 returned automatically with its original loader and boot order.
The one-shot selection cleared and the restored observation slot passed
all checksums. All four USB root hubs, the keyboard and touchpad were
present. A checksummed 8 MiB Wi-Fi transfer succeeded on Image74.

### Two devices tests on one boot

Trial AJ uses AI's kernel patches and device tree with a new build
identifier. It keeps the same delayed charger connection and leaves
the keyboard and charger in place. Only a fully verified first return
allows a second request. The script waits at least five seconds after
the first return and records the start and end of each request using
boot uptime.

Before each request the diagnostic clears the trace and checks the
previous PM counters. It separates the driver messages at the start
of each preparation pass and rejects missing or extra passes. It
checks the entire log for faults and repeat USB registrations, then
compares USB paths and preparation positions across the two requests.
Both requests must complete the five device-test waits. A changed hub
runtime state is reported separately because it can change the need
for a preliminary bus resume.

All 14 ARM64 VM cases gave the expected verdicts. The unmodified
diagnostic stopped after QEMU reset xHCI on the first return. A
separate VM-only control required QEMU's specific reset signature
to exercise the second request. Its two returns each had 57 suspend
and 57 resume callbacks. Other cases rejected a second reset, changed
positions, replayed logs and stale counters. The tablet script requires
both controllers to restore without a reset on both requests.

**Tablet result, December 18.** One RAM-only boot reported
`TWICE 07 PASS`. The keyboard and primary hosts registered once each
at 0.632 s and 65.606 s. The queued worker handled the primary host.
The first sample with charger power and a partner was at 65.72 s.

| Measurement | First request | Second request |
|---|---:|---:|
| Start to return, seconds since boot | 96.12–102.44 | 107.69–113.96 |
| Elapsed seconds | 6.32 | 6.27 |
| Prepared / completed | 1,198 / 1,198 | 1,198 / 1,198 |
| Regular suspend / resume callbacks | 289 / 285 | 289 / 285 |
| Primary USB branch suspend / resume callbacks | 4 / 4 | 4 / 4 |
| Completed wait iterations | 5 / 5 | 5 / 5 |
| Cumulative PM successes / failures | 1 / 0 | 2 / 0 |
| Sleep loops | 0 | 0 |

The second request started 5.25 seconds after the first returned.
The positions stayed at 1183, 1184, 1187 and 1192. Both primary
hubs started each request runtime-suspended and each bus resumed
once before suspend and once afterward. Both xHCI controllers restored
without a reset. The keyboard, its host and the Wi-Fi endpoint each
completed a suspend and resume callback per request. Neither cycle
reported a matching fault.

Image74 returned automatically. The loader hash and boot order matched,
the one-shot selection cleared and all restored observation files passed
their checksums. On this recovery boot the keyboard host owned `usb1`
and `usb2`, and the primary host owned `usb3` and `usb4`. An 8 MiB
transfer over Wi-Fi passed its checksum on Image74.

This reproduces the complete regular device transition twice without
another charger insertion. It does not test wake, network reassociation
or power loss in deep idle. The next comparison is a guarded platform
test with the same delayed registration. In this tree, the platform
test runs late and noirq callbacks and unwinds before the s2idle loop.

### Platform test after queued retry

The next private build keeps the delayed charger connection, queued
retry and synchronous callbacks. It accepts a single platform test.
After the regular callbacks it runs late suspend and noirq suspend,
waits five iterations and unwinds through noirq resume, early resume
and the regular return path. This build removes the call into the
suspend-to-idle loop. A missed test stop returns an error.

The trace checker requires all eight phases in order, including
prepare and complete. It pairs callback starts with successful ends
and checks both USB parents, the Wi-Fi PCIe bridge and the Wi-Fi
endpoint in both noirq phases. It also requires late and early
callbacks for the endpoint. The screen reports the Wi-Fi link state
and L2 counter before turnoff and before reset. A PCIe L2 timeout
gets a separate warning even when all the callbacks return success.
The DWC3 L2 reading refers to the USB PHY.

All 16 ARM64 VM cases gave the expected verdicts. The normal VM
run completed all eight phases and five waits, then flagged QEMU's
controller reset. The kernel rejected the wrong test level before
preparing devices. A separate control that hid the noirq resume
phase from the checker failed trace validation even though the PM
success counter advanced. Other controls covered lost bus records,
partial callbacks and early return. Host tests included 285 checks
of traces and driver messages. Replays used archived tablet traces
with synthetic position records and sleep markers removed. These
check the parser only.

**Tablet result, December 18.** One watched RAM-only boot reported
`PLATFORM 07 PASS` with a PCIe L2 warning. The primary host registered
once at 67.590 s through the queued worker. Charger power and the
Type-C partner were both visible at 67.76 s. The request ran from
98.09 to 106.12 seconds after boot, an elapsed time of 8.03 seconds.

| Measurement | Result |
|---|---:|
| Prepared / completed | 1,198 / 1,198 |
| Regular suspend / resume callbacks | 289 / 285 |
| Late suspend / early resume callbacks | 8 / 10 |
| Noirq suspend / resume callbacks | 57 / 58 |
| Tracked USB and PCI devices in noirq, down / up | 4 / 4 |
| Phases completed | 8 |
| Wait iterations completed / requested | 5 / 5 |
| PM successes / failures | 1 / 0 |
| Sleep loops | 0 |

The primary branch kept positions 1183, 1184, 1187 and 1192. Both
primary hubs began runtime-suspended. The primary parent restored all
11 clocks. Both xHCI controllers reported zero state loss and zero
resets. The fault filter found no matching messages, including SMMU
faults. The keyboard and Wi-Fi endpoint returned successfully from
their regular callbacks.

The Wi-Fi PCIe L2 counter read zero at both samples. The timeout
reported link state `0x11`, also sampled just before reset. The USB
PHY reported L2 entry. The callback result therefore leaves a separate
Wi-Fi link issue open. The test excludes real sleep by design and
cannot establish USB or SMMU recovery after power loss.

Image74 returned automatically. The loader hash and permanent boot
order matched, the one-shot selection cleared and the restored
observation slot passed its checksums. Both USB hosts enumerated
their root hubs, the keyboard and touchpad were present and an 8 MiB
Wi-Fi transfer passed its checksum on Image74. This verifies the
recovery boot. Wi-Fi reassociation after sleep remains untested on
the queued-retry path.

The next comparison is a single watched, timed sleep in RAM with
the same delayed charger connection and a backup wake source.
Measure deep residency and distinguish successful controller
reinitialization after state loss from simple retention. Check for
SMMU faults and confirm the keyboard and Wi-Fi endpoint recover
before restarting.

### Timed sleep after queued retry

The private NAP trial keeps the same charger sequence, USB ordering
checks and synchronous callbacks. One successful preparation consumes
the request. Only the tablet can enter the idle loop. The kernel
requires EL1, CPU0 online, a 19.2 MHz counter, an unmasked timer and
a 45-second target. The RAM test checks power-button wake before
arming the timer. This is the previously tested CPU0 virtual timer
experiment. The PMIC alarm stays disabled. The timer interval starts
at idle entry, so the time spent writing the suspend request also
includes device transitions.

The result screen compares the machine-suspend interval with CPU0's
programmed deadline and checks PSCI returns and timer restoration on
all eight CPUs. It measures the change in DDR D4 time and compares
it with AOSD, CXSD and DDR accumulated durations. For this trial,
the four changes must be positive, fit within the measured request
plus half a second of sampling margin and agree with D4 within
100 milliseconds. Those tolerances are diagnostic choices. Report
the actual residency separately.

A controller can keep its state or report lost state and successfully
reinitialize. In the latter case the screen must show `Lost 1`,
`Forced 1`, `Reset 1` and final `RC 0`. In that branch `Run -115`
is the initial value of an unused handshake result. The controller
has taken the reset path, which checks both host start calls instead.
An unexplained reset fails the check. The RAM test looks for the
keyboard, touchpad and Wi-Fi PHY again five seconds after return.
It has no Wi-Fi credentials and cannot test network reassociation.

Before the tablet boot, 18 ARM64 VM cases gave the expected verdicts,
including refusal of real sleep in the VM and rejection of a second
request. The timer admission check accepted one of 2,820 simulated
configurations. The trace and driver parsers passed 303 checks,
including replay of earlier real sleep traces with synthetic position
records. BusyBox also rejected missing or inconsistent residency data
and incorrect timer records.

**Tablet result, December 18.** One watched RAM-only boot reported
`NAP 07 PASS` with a PCIe L2 warning. The keyboard host registered at
0.524 s and the primary host at 67.650 s through the queued worker.
The charger and partner were visible at 67.74 s. The request began at
98.09 s, the same displayed boot age as the platform test. The
preparation positions again read 1183, 1184, 1187 and 1192. All eight
phases completed with the same callback counts as the platform test.
This time there was one machine-suspend interval.

| Measurement | NAP |
|---|---:|
| Machine suspend | 45.004 s |
| DDR D4 | 39.294 s |
| D4 as a share of machine suspend | 87.3% |
| AOSD | 39.290 s |
| CXSD | 39.293 s |
| DDR accumulated duration change | 39.294 s |
| CPU0 deadline reached | 1 |
| Timer restorations | 8 / 8 |
| PM successes / failures | 1 / 0 |

Both xHCI controllers reported lost state, forced a reset and returned
success. Neither had lost state in the preceding platform test. The
primary parent restored all 11 clocks. Both primary buses suspended
and resumed once after their preliminary resumes. The log filter
found no matching SMMU or host faults and the kernel remained
untainted. Seven keyboard-related input records, including the
touchpad, and the Wi-Fi PHY were present after wake. The Wi-Fi
PCIe L2 count again stayed at zero with a timeout at `0x11`.

This establishes one timed wake after deep residency with delayed USB
registration and the queued retry. The matched request age helps
compare controller state across the two tests. The timer setting and
entry into idle both changed, so this pair cannot isolate the timer's
effect. The charger stayed connected throughout sleep. This run
provides no battery-drain measurement.

Image74 returned automatically. The original observation slot passed
its checksums after restoration. The one-shot selection cleared and
the loader hash and boot order matched. The primary host enumerated
first on this recovery boot and owned `usb1` and `usb2`. The keyboard
host owned `usb3` and `usb4`. An 8 MiB Wi-Fi transfer on Image74
passed its checksum. The next comparison is two timed wakes on one
boot, with the same charger connection and a fresh set of counter
baselines for each request. Stop after any failed first return.

### Two timed wakes after queued retry

The private DOUBLE test repeats the 45-second NAP request on the same
boot with the charger left in place. The kernel clears the arm flag
after each successful preparation and rejects a third request even if
rearmed. The RAM test checks that the flag cleared. It stops after a
failed first return. As in NAP, a Wi-Fi PCIe L2 timeout is a separate
warning when all device callbacks and recovery checks succeed.

The first result must include deep residency, a CPU0 deadline hit,
timer restoration on all eight CPUs, successful controller recovery,
the keyboard, touchpad and Wi-Fi PHY. Before rearming, the test checks
the USB paths, power source, wake settings and cumulative PM counters
again. It reads new hardware baselines and rejects any decrease from
the previous return. Each request starts with an empty trace buffer.
Driver records are separated at the start of preparation. The fault
check covers the entire kernel log, including the gap between requests.
The second return must match the first USB preparation positions.

All 26 ARM64 VM cases produced their expected results. The unmodified
test stopped after the first emulated controller reset. A VM-only
variant accepted that specific QEMU reset so it could exercise the
second request and verify that a third was refused with `-EINVAL`.
Other cases checked stale logs, changed device order and faults between
requests. The VM used the platform test with the sleep loop blocked.

**Tablet result, December 18.** One watched RAM-only boot reported
`DOUBLE 07 PASS`, with two verified returns and a PCIe L2 warning.
The keyboard host registered at 0.617 s and the primary host through
the deferred worker at 66.626 s. Power and the Type-C partner were
visible at 66.72 s. The second request began 13.32 s after the first
returned.

| Measurement | First sleep | Second sleep |
|---|---:|---:|
| Request to return, seconds since boot | 97.17–145.54 | 158.86–207.24 |
| Machine suspend | 45.004 s | 45.004 s |
| DDR D4 | 38.316 s | 37.594 s |
| D4 as a share of machine suspend | 85.1% | 83.5% |
| AOSD | 38.312 s | 37.589 s |
| CXSD | 38.314 s | 37.592 s |
| DDR accumulated duration change | 38.316 s | 37.594 s |
| CPU0 deadline reached | 1 | 1 |
| Timer restorations | 8 / 8 | 8 / 8 |
| Cumulative PM successes / failures | 1 / 0 | 2 / 0 |

Both cycles kept the primary USB preparation positions at 1183, 1184,
1187 and 1192. Both completed all eight phases and restored all 11
primary DWC3 clocks. On each wake, both xHCI controllers lost state,
reset and returned success. The fault filter found no matching SMMU
or host errors. Seven keyboard input records, including the touchpad,
and the Wi-Fi PHY were present after each wake. The Wi-Fi PCIe link
timed out at `0x11` both times with no recorded L2 entry.

Together with NAP, this gives three timed wakes across two RAM boots
after delayed USB registration. Both DOUBLE requests used the same
timer setting and external power. The second ran later and followed
a controller reset, so the 0.722 s decrease in D4 cannot be attributed
to boot age alone.

Image74 returned automatically with the original loader hash and
boot order. The one-shot selection cleared. The original observation
slot passed its checksums after restoration. The keyboard host owned
`usb1` and `usb2`, and the primary host owned `usb3` and `usb4`.
An 8 MiB Wi-Fi transfer passed its checksum on Image74. The RAM trial
could only check for the Wi-Fi device, so reassociation after sleep
remains unverified.

The [earlier U and V resets](#resets-after-late-usb-host-registration)
followed a different sequence. The tablet slept on battery before
the charger first brought up the primary USB host. DOUBLE requires
both primary hubs before the first request, and its DWC3 guard rejects
a controller first bound after a PM cycle. Repeating DOUBLE cannot
test that sequence. For a separate RAM trial, first verify a battery
wake while the primary host is still deferred. After connecting the
charger, check the worker, parent order and both hubs before allowing
a second request. Keep the late-host refusal on any mismatch.

### Battery wake before primary USB registration

The private CROSS build keeps DOUBLE's two 45-second CPU0 deadlines
and device tree. The first request targets about 97 seconds after
boot to match DOUBLE. Only the keyboard controller should be bound.
The test verifies that the primary controller is waiting for a USB-C
partner, that both ports are empty and that the battery is discharging.
It checks the order of the keyboard controller and its two hubs on
this first request. An unbound platform device can still appear in
the trace. Its name alone does not prove the DWC3 driver ran.

Only after a verified battery wake does the screen ask for the charger.
The test requires a new primary xHCI registration after that prompt,
a single DWC3 bind marked late on the deferred worker, and two new
root hubs. A kernel log marker separates the events because the log
clock and the uptime clock can diverge across sleep. The second request
follows about 30 seconds after the test sees the hubs and charger.

Linux [suspends children before parents and resumes parents first](https://docs.kernel.org/driver-api/pm/devices.html#call-sequence-guarantees).
The second request checks the primary parent, xHCI child and both
hubs before and after preparation. The private kernel allows the
late DWC3 prepare callback only for the exact primary device selected
by the initial order check on the second armed request. Any mismatch
in the prepared list stops regular suspend. Each wake must pass the
timer, residency, callback, input, Wi-Fi PHY and fault checks. The
second wake also requires successful recovery of both controllers.

The host tests covered all 24 orderings on each host and 495 parser cases,
including replay of battery traces with synthetic position records.
Eleven simulated charger sequences accepted the expected transition
and rejected early power, a second partner, missing deferral, incomplete
registration, incorrect worker and bind records, a missing marker,
duplicate registration, disabled wake and a wrong PM count.
All 26 ARM64 VM cases produced the expected results using the new
kernel image. As with DOUBLE, the VM used the platform test and
needed a separate fixture to exercise the second request after QEMU's
controller reset.

**Separate recovery event.** Before CROSS was staged, the Image74 boot
that followed DOUBLE ended unexpectedly. Its journal stopped at about
113 seconds of uptime without a system suspend entry or a shutdown
record. The next Image74 boot reported ext4 journal recovery. Neither
pstore location contained a record. The cause and the time of the
interruption are unknown. This event followed the successful slot
restoration and Wi-Fi transfer on Image74.

**December 24 follow-up.** Of twelve consecutive boot journals
ending with the 10:48 UTC startup, five recorded ext4 recovery.
Each followed an Image74 session with no recorded suspend entry,
remote processor crash or orderly shutdown. The three intervening
audio diagnostic boots had shutdown records and the next boots
did not need recovery. The last interruption happened after
returning to Image74 and restoring the normal speaker controls.
There was no speaker test running. Both pstore locations were
empty. The same ten ramoops header errors appeared after clean
and unclean stops, so the errors do not distinguish the two.
These observations identify neither the reset source nor the
time of the interruption. Keep them separate from failures during
a requested suspend.

**Tablet result, December 18.** One watched RAM-only boot reported
`CROSS 07 PASS` with both returns verified. The first sleep completed
with the primary host still deferred. After wake, the test saw power
and the Type-C partner at 157.69 seconds of uptime and both the new
driver and fourth root hub at 158.69 seconds. The single primary bind
reported `late=1 utmi=0 wake=1 worker=1`. The second request started
30.27 seconds after the host and hub were observed. Use the uptime
readings for this interval. The primary registration message carried
a separate kernel log timestamp of 112.738 seconds.

| Measurement | Battery | After first charger connection |
|---|---:|---:|
| Request to return, seconds since boot | 97.19–145.41 | 188.96–237.32 |
| Machine suspend | 45.004 s | 45.004 s |
| DDR D4 | 38.438 s | 44.803 s |
| D4 as a share of machine suspend | 85.4% | 99.6% |
| AOSD | 38.436 s | 44.799 s |
| CXSD | 38.437 s | 44.801 s |
| DDR accumulated duration change | 38.438 s | 44.803 s |
| Timer restorations | 8 / 8 | 8 / 8 |
| Cumulative PM successes / failures | 1 / 0 | 2 / 0 |

Both requests reached the CPU0 deadline and completed all eight
callback phases. The keyboard controller lost state and reinitialized
on both returns. The primary controller joined for the second request
with the same preparation positions as DOUBLE (1183, 1184, 1187,
1192). It restored all 11 DWC3 clocks and successfully reinitialized
xHCI after state loss. Both wakes showed seven input records, a Wi-Fi
PHY and zero matching faults. The PCIe L2 count remained zero with a
timeout at `0x11` on both requests.

The first request started within 0.02 seconds of DOUBLE's first
request and spent 0.122 seconds longer in D4. The second started
30.10 seconds later in boot time than DOUBLE's second and spent
7.209 seconds longer in D4. The order of charging and first sleep
also changed. This pair cannot isolate a boot-age effect or establish
that charging improves residency. D4 time does not measure energy use.

This is one successful return through the battery-to-charger sequence
that preceded the U and V resets. The RAM environment, sleep duration
and kernel differ from those runs. Repeatability in a normal session,
network reassociation and sustained battery drain remain open.

Image74 returned automatically without a journal recovery message.
The loader hash, boot order and restored observation files matched,
with no pending one-shot selection. The primary host now owned `usb1`
and `usb2`, and the keyboard host owned `usb3` and `usb4`. The
keyboard and touchpad enumerated. An 8 MiB Wi-Fi transfer on this
fresh boot passed its checksum. The temporary sleep inhibitor was
active.

For a timing control, keep the charger connected across both requests
as in DOUBLE and delay the second request to about 189 seconds of
uptime. Keep both deadlines at 45 seconds. Compare the second D4
duration with CROSS and DOUBLE. This changes the time awake between
requests along with boot age. A separate fresh boot with the first
request at 189 seconds would help distinguish those effects.

### Full Ubuntu test with queued USB retry

The private AO kernel combines the queued retry with xHCI state-loss
detection and the CPU0 wake timer. It uses the same DTB as CROSS.
The initramfs hands off to the installed Ubuntu system. The normal
filesystems are mounted. Each request needs a separate one-use arm
and synchronous suspend. Before and after device preparation the kernel
checks that each bound USB parent precedes its host and that the host
precedes both root hubs. The keyboard host must be present. The primary
host may be deferred. The other Type-C host must remain unbound.

A host test exercised all 24 permutations for each controller. Four
ARM64 VM boots compared direct and queued retries on a synthetic device
tree with 0 and 300 ms gaps. In both direct cases the host preceded
its parent. Both queued cases put the parent first. These tests grade
the registration order only. The VM uses an emulated xHCI controller
and skips the tablet-specific suspend guard.

**Tablet result, December 18.** AO booted Ubuntu once through the
existing one-shot entry. The original test slot was restored and
verified before either request. At the login screen, with the keyboard
attached, external display disconnected and WoWLAN off, both USB-C
controllers initially awaited a partner. The keyboard host was active.
Both requests used the normal login manager suspend path with the CPU0
timer set for 45 seconds. The boot ID stayed the same throughout.

| Measurement | Battery | Charger connected |
|---|---:|---:|
| Machine suspend interval, seconds since boot | 97.618–142.624 | 226.338–271.342 |
| Machine suspend | 45.006 s | 45.004 s |
| DDR D4 | 42.990 s | 44.866 s |
| D4 share of machine suspend | 95.5% | 99.7% |
| AOSD / CXSD | 42.988 / 42.989 s | 44.856 / 44.862 s |
| Timer restorations | 8 / 8 | 8 / 8 |
| Callback ends with zero status | 3,285 / 3,285 | 3,321 / 3,321 |
| PM exit to NetworkManager global connectivity | 9.74 s | 9.71 s |

The first charger connection after wake registered the primary controller
on the deferred worker. The next suspend entry followed 30.74 seconds
later on the kernel log clock. Both checks of the PM list placed DWC3
at 1278 and xHCI at 1279, ahead of both hubs. The regular suspend
trace ran `usb4`, `usb3`, xHCI, then DWC3. Resume reversed that order.
DWC3 restored all 11 clocks. Each active xHCI controller detected lost
state and reinitialized successfully. No matching SMMU fault appeared.
The restore trace's run value of `-115` is the initial sentinel on the
reset path. The actual return code was zero.

Wi-Fi returned automatically. An 8 MiB SSH download over the wireless
interface matched its checksum before sleep and after each return.
The keyboard answered USB status requests after both wakes. The operator
confirmed display updates, pointer movement and keyboard input after
the second. The Wi-Fi PCIe link still timed out entering L2 at `0x11`
both times. The first return logged a failed service announcement and
packet handling error. At boot and both returns ath12k reported a large
QMI allocation failure followed by firmware identification. These logs
merit follow-up despite successful transfers.

**December 19 audio recovery check on the same AO boot.** With the
desktop locked and the charger connected, a third request at about
four hours of uptime returned by CPU0 timer after 45.004 s. DDR D4
advanced 34.435 s (76.5%), AOSD 34.430 s and CXSD 34.433 s. All eight
CPU timers were restored and all 3,339 device callback ends reported
zero status. NetworkManager regained global connectivity 9.70 s after
PM exit. An 8 MiB synthetic SSH transfer passed its checksum. The PCIe
L2 timeout at `0x11` recurred. This interval has lower
D4 residency than the two early trials. Boot age, the active desktop
session and preceding workload changed together. The charger was
connected so this gives no battery drain estimate.

Both speaker codecs remained attached. PipeWire, WirePlumber and the
PulseAudio compatibility server retained their process IDs and start
times. A 720 Hz left tone and 1080 Hz right tone were audible to both
microphones and the derived voice input before and after sleep. All
six three-second channel measurements delivered 144,000 samples each.
Tone amplitudes changed by at most 2.3 dB. The first post-wake window
also reached full scale on both stereo channels and the voice mix.
Only the peak over the whole window was retained, so its timing and
cause are unknown. A subsequent quiet start peaked at 162/172 stereo
and 35 mono on the 16-bit scale with no clipping. The capture PCMs
closed at idle. Audio routing recovered, but clean first capture
after system sleep remains unverified.

The battery gauge changed by only 0.01 Wh across the first 49-second
sample including transitions. This is too short for a standby drain
estimate. The charger was online for the second test and the battery
reported that it was not charging. The first request closely matched
the age of CROSS, but the second began later and userspace changed.
Neither boot age nor timer dependence is isolated. This confirms one
successful full-OS reproduction of the sequence with the ordering fix.
It does not establish the cause of every earlier reset. The timer and
one-use arm were cleared and the sleep inhibitor was active at handoff.

### Reference-clock comparison

As a cross-check, 29 archived October runs had a pre-request excerpt
of the reference-clock supply votes. Retaining row order and normalizing
whitespace gave eight distinct excerpts. Each of the seven runs with a
last marker at `dpm_suspend begin` matched a run that completed device
resume. The two matching groups contained 6 and 1 interrupted runs and
11 and 4 returns, respectively. These static readings cannot separate
the outcomes or rule out a transient change during suspend.

### Combined suspend and microphone candidate

The December 19 merge starts from mic1219. It keeps the VA unmute delay
and three-channel DMA mapping. It carries over the AO system-sleep-only
CL5 and SS3 states, active-only clock inputs, initial RPMh sleep votes
and DDR statistics refresh. It also requests the PZ36 Wi-Fi variant and
includes the ath12k restart and scan-priority changes.

On this board at EL1, the PSCI helper temporarily enables an unmasked
virtual timer only during s2idle and only if its control register is zero.
It places the compare 2^44 ticks ahead, about 10.6 days at 19.2 MHz, and
restores the stopped timer and previous compare on return, including
PSCI errors. This is an experimental workaround. It supplies no short
wake alarm. The [host test](../tests/test_psci_timer.py) mocks register
access and PSCI. It cannot test firmware behavior.

The DWC3 retry runs on a freezable queue and asks the driver core to
retry each deferred controller. This preserves parent-before-child
preparation order during late registration. The keyboard and primary
USB hosts check retained controller state before restoring registers.
A mismatch requests xHCI reinitialization before normal operation.
The eUSB wake changes also cover the empty keyboard port. No SMMU
bypass or relaxed DMA protection is involved.

The merge omits AO's one-use suspend gate, lab-only USB topology checks,
forced CPU0 deadline, debug serial port changes and display experiments.
Normal lid and idle policy governs suspend. Use the matching kernel and
DTB together. Previous AO observations do not validate this combination.

#### Physical lid test on merge1219

The [combined build](build-validation.md#december-19-2026-combined-sleep-and-microphone-kernel)
booted Ubuntu at EL1. The one-shot slot was restored before testing.
The greeter was active with the keyboard attached, KVM disconnected,
WoWLAN disabled, synchronous device PM and no diagnostic wake timer.
The operator closed and reopened the lid. The suspend interval comes
from the boot-clock `machine_suspend` trace. Firmware durations use
19.2 MHz ticks. DDR D4 is a measure of deep residency within s2idle.

On battery, entry began at 86.688 s since boot and lasted 148.378 s.
DDR D4 advanced 136.560 s (92.04%), AOSD 136.558 s and CXSD 136.559 s.
The wake IRQ mapped to GPIO 92. The keyboard host detected lost state,
both root hubs reported a reset or power loss, and the keyboard answered
a USB status request. Wi-Fi regained global connectivity 9.70 s after PM
exit and an 8 MiB synthetic transfer passed its checksum. PCIe still
timed out entering L2 at 0x11. The ath12k QMI allocation warning recurred.
No corresponding SMMU fault was logged. Suspend statistics showed one
success and zero failures. The trace recorded 3,191 callback starts and
ends. A parser compared the final field with `0` instead of `err=0`.
The trace was released before the mistake was found, so the exact
number of nonzero callback returns is unknown for this first cycle.

The battery gauge fell from 42.54 to 42.48 Wh over 185.41 s including
awake time and the transitions. This cannot isolate sleep power.
PipeWire, WirePlumber and the PulseAudio server retained their process
IDs. The stereo pair and Voice each detected both test tones before
and after sleep. After wake the first capture peaked at 284/274 and
165 respectively on the signed 16-bit scale. A subsequent immediate
ALSA stereo start peaked at −48.3 dBFS in the first 10 ms. Native
three-channel mode returned 144,000 frames at 48 kHz with both tones
on every input. The mixer and stereo default were restored.

**Second lid cycle, charger connected.** After the first return the
charger brought up the previously deferred primary USB host. At 363.476 s
since boot the next suspend interval began. It lasted 85.026 s. DDR D4
advanced 73.360 s over three entries (86.28%). GPIO 92 woke the tablet
again. The operator confirmed both screen returns on the same boot.

The primary host's regular suspend order was usb4, usb3, xHCI, DWC3.
Regular resume reversed it. Both xHCI hosts detected lost state and all
four root hubs reported a reset or loss of power. The corrected parser
counted 3,229 callback starts and 3,229 ends with `err=0`. All 6,488
trace entries were retained. The keyboard answered a status request.
Wi-Fi regained global connectivity in 9.64 s and the 8 MiB checksum
matched again. No SMMU context fault appeared. The PCIe L2 timeout and
ath12k allocation warning recurred. No external USB data device was tested.

All three audio services retained their process IDs. First desktop
capture peaks were 271/317 for stereo and 146 for Voice. Immediate
raw stereo startup peaked at −47.8 dBFS in the first 10 ms. All three
native inputs again returned both tones in 144,000 frames. Capture
closed at idle. Only measurements were kept. The early MultiMedia1
playback routing warning still occurred during boot.

Final suspend counters were 2 successes and 0 failures. The one-shot
selection was consumed, Image74 remained the default and no sleep
blocker remained. Two cycles in one boot do not establish cross-boot
reliability, long-term drain or which change explains each earlier reset.

## Wi-Fi and Bluetooth

### An exact board-data match that was missing in October

Four independent checks line up.

1. The tablet's OEM description supplies `BDF_PZ36`. The observed WLAN IDs
   are `17cb:1107`, subsystem `105b:e0ef`, QMI chip 2, board 255. The PCI
   device has the expected DT node. No SMBIOS type 248 entry was reported.
2. Board lines 1253–1273 omit `qcom,calibration-variant`. In
   `ath12k/qmi.c:3019–3034` the driver checks SMBIOS, DT, then ACPI. In
   `core.c:829–850` it reads the DT string literally. The ACPI path strips
   the `BDF_` prefix. The DT candidate is **`qcom,calibration-variant = "PZ36";`**
   in `wifi@0`. The sibling A14 uses its own distinct variant.
3. Neither original board archive lists PZ36. The December initramfs contains
   an uncompressed board archive. The locally installed plain file could
   shadow a packaged compressed update. Check both and the actual boot archive.
4. [Linux-firmware commit 13c0f7407dba](https://kernel.googlesource.com/pub/scm/linux/kernel/git/firmware/linux-firmware/+/13c0f7407dba912d9f29acd230e825977f28a0d6)
   on November 30 adds the exact PCI/QMI key with `variant=PZ36`. Parsing
   the board records in memory showed the installed generic record and the
   new generic record are byte-identical by SHA-256. The PZ36 record differs.
   The commit describes another ASUS system, so the matching OEM string and
   full device key matter more than the commit title.

**Why both pieces matter.** `core.c:255–315,557–615` falls back to the
unqualified board name when a variant lookup misses. The WCN7850 selects this full PCI key in
`ath12k/wifi7/pci.c:134–135`. Updating only the
archive can keep the same bytes. A DT-only change can silently fall back.
The pinned PCI binding also rejects this property. Review the
[WCN7850 binding change](https://lists.openwall.net/linux-kernel/2026/09/07/1945)
and run schema checks alongside the DT change.

**Follow-up on the PZ13.** Two one-time EFI boots used the same updated
board archive from 13c0f7407dba and the same WLAN firmware. The only
compiled DT difference was the selector. Instrumentation at the successful
ath12k lookup confirmed the key and SHA-256 against separately parsed
records. A selected the generic payload and B selected PZ36. Both associated
on 2437 MHz about 23 seconds after boot and completed a verified 8 MiB SSH
transfer. This confirms the selector works. The two brief transfers do
not establish a performance difference.

B later completed SAE on 6375 MHz with a 320 MHz EHT link. A verified
8 MiB SSH transfer from the tablet reached 494 Mbit/s. Only B was tested
on that network in this comparison. This is one successful connection.
It cannot attribute the success to PZ36 or establish resume reliability.

Both trials limited both clusters to CL4, left per-CPU idle states alone
and disabled sleep and onboard sound for the test. Both reached the greeter
and each logged one failed page flip. These trials provide no independent
control for CL4, no idle residency data and no evidence of a reset fix.

### Track separate wireless outcomes

- **6 GHz SAE.** November failures had beacons, firmware TX acknowledgement
  and no received authentication reply. A later Image74 baseline associated
  at 6 GHz and 160 MHz. Record channel, band, AP and firmware revision, signal,
  regulatory power type, SAE stage and success rate on a controlled network.
  Correlate AP-side transmit evidence with client receipt. Test a second AP.
  Distinguish a return to 5 GHz, failed SAE and a later four-way timeout.
- **WoW-off resume.** In `ath12k/core.c:891–921`, pdev creation registers
  thermal devices and creates debugfs files. Destruction removes thermal
  devices but the files in `debugfs.c:1295–1333` belong to the longer-lived
  SoC directory. The restart path tears thermal devices down in
  `core.c:1423–1429` and signals completion at line 1713. Check one creation per SoC lifetime and unregister only at
  the matching boundary. Gate thermal child registration on parent readiness
  without blocking a restart completion that the parent itself awaits.
  Test repeated cycle counts, exactly one hwmon child and no duplicate files.
  The QRTR resume HELLO is already in `net/qrtr/mhi.c:183–216`.
- **WoW and recovery.** A prior failure lost the PCIe device before MHI and
  WMI timeouts. [Other WCN7850 reports](https://www.mail-archive.com/ubuntu-bugs%40lists.ubuntu.com/msg6326819.html)
  involve the same firmware family. Compare the [recovery ordering series](https://lore-kernel.gnuweeb.org/ath12k/20261210-b4-ath12k-recovery-ce-rings-v1-3-013c29fd2719%40gmail.com/T/)
  for command submission after teardown. Its AP tests prove little about this
  laptop's trigger. Audit scan cancellation, failed restart and delayed work
  against object lifetime. The existing workqueue flag correction covers a
  reclaim warning only. Do not use a forced radio crash on the daily driver.
- **Bluetooth.** The test build loaded both required files early. Image74
  still logs early lookup failures. Check controller initialization count and
  reconnect time independently of WLAN. Shared supplies make simultaneous
  radio changes a poor control. The fallback has a matching `hid_xpadneo`
  module. The December test release lacks one. Build against the exact release
  if that controller is needed and validate reconnect separately.

## Display, GPU and USB-C

### Login freeze

The kernel rejected a direct switch of primary planes 48 and 54 between
CRTCs 108 and 109 in `drivers/gpu/drm/drm_atomic.c:895–899`. Both outputs
were active while the saved login layout wanted external-only. A layout
change and VT switch alone did not recover it. Blanking both outputs released
the planes and allowed the assignments to reverse. This is a display failure
even when the pointer appears frozen. After the profile correction, trial B
reached an unlocked Wayland session with both outputs enabled. The shell
responded and a framebuffer changed during a 70-second sample. The single
failed page flip belonged to the greeter. No failures appeared in the user
shell through seven minutes. Repeated handoffs still need testing.

The installed Ubuntu Mutter 50.1-0ubuntu2.2 and candidate 50.1-0ubuntu2.6
already include [Mutter's plane-reuse change](https://browse.dgit.debian.org/mutter.git/commit/src/backends/native?id=6f7b463b1d2582f9caf17a20ef38c7c7b40528ea).
The remaining suspect is a **new compositor inheriting running hardware**.
[Mutter's plane initialization](https://github.com/GNOME/mutter/blob/50.1/src/backends/native/meta-kms-plane.c#L746-L780)
reads possible CRTCs without importing the current binding.
[Assignment](https://github.com/GNOME/mutter/blob/50.1/src/backends/native/meta-crtc-kms.c#L260-L420)
uses process-local state. [Atomic submission](https://github.com/GNOME/mutter/blob/50.1/src/backends/native/meta-kms-impl-device-atomic.c#L1150-L1260)
can put disable and reassignment in the same commit.

**Follow-up on plane ownership.** In the pinned driver's
`dpu_plane_init_common()`, the allocation ignores `possible_crtcs` and passes
`0xff` for every plane. B confirmed that mask on all ten planes. C and D
tested the supplied mask for overlays and zero for primary and cursor planes
on this board. DRM assigns a zero mask to the matching CRTC during
initialization. The observed primary masks were 1, 2, 4, 8 and cursor masks
were 1, 2. External-only kept plane 54 on CRTC 109 and released plane 48.
Restoring the mirror and running 600 Wayland Vulkan frames updated both
outputs. Two early failed flips still occurred on some boots. No direct
CRTC-switch diagnosis was captured for these transient failures.

Test a fresh compositor taking over A→0 and B→1, selecting only output 1,
then returning to dual. Record actual plane bindings immediately before
handoff and the first requested assignments, including cursor planes.
Require reuse of B on 1 or a completed detach before moving A. Include
failed-commit retries and VT reacquisition. Preserve the DRM check. Keep the
internal panel primary for now. An unconditional blank at every login would
hide useful failure evidence.

### Separate display driver defects and hypotheses

| Path | Finding | Test before merging |
| --- | --- | --- |
| Hotplug replay | Aggregate lines 87–104 synchronously replay connected from `hpd_enable`. During resume `drm_bridge.c:1566–1584` holds the HPD state mutex and `drm_probe_helper.c:305–316` has yet to mark polling active. With no desktop master, `drm_fbdev_helper.c:1815–1825` can probe again and re-enter polling. This could explain older GDM-stopped completion hangs. [A similar approach was withdrawn](https://lists.openwall.net/linux-kernel/2026/11/29/1377). | Model a connected bridge under fbdev and lockdep, then repeat with desktop master. Compare [deferred replay](https://lists.openwall.net/linux-kernel/2026/08/03/672) and [disconnect handling](https://lists.openwall.net/linux-kernel/2026/11/29/1376). Serialize latest state and cancel work on disable and unbind. Require a blocked stack before attributing a hang. |
| DisplayPort power and training | `msm/dp/dp_display.c:421–450,509,926–981` permits reference accumulation on repeated high/detect. `dp_display.c:663–675` and `dp_ctrl.c:2631–2637` can train twice and discard the second result. | Compare [December DP series](https://lkml.rescloud.iu.edu/2612.0/06803.html). Count training attempts and trace `rpm:rpm_usage` through duplicate detect and unplug. Verify native HPD versus USB-C AUX timeout handling. Preserve zero as success for the pinned `drm_dp_dpcd_read_link_status()`. |
| DPU color resources | `dpu_rm.c:335,361,421–422` can clear another CRTC's DSPP0 reservation when no block was requested. Copied mixer state in `dpu_crtc.c:1164,1483–1484,1526` can retain a stale DSPP pointer after removal. | A owns DSPP0 and B requests none. Verify A keeps it and B has no pointer. Toggle gamma on/off/on, disable the previous hardware state and reacquire on re-add. Review [Qualcomm resource changes](https://www.mail-archive.com/dri-devel@lists.freedesktop.org/msg646569.html) against existing local changes. The login rejection occurs earlier. |
| Adreno | The patch resumes scheduling even if `pm_runtime_force_resume()` failed. `msm_gpu.c:800–802` ignores runtime get and hardware initialization failures. | Simulate each failure. Require no register access after a power error, balanced references, errored fences and recoverable queues. A prior successful GPU soak did not exercise this path. |

### USB, retimers and power delivery

- The latest Image74 resume sequence created a PD child and a Type-C partner
  while their parents were still sleeping. The local UCSI patch clears
  connector state and checks registration errors. `ucsi_glink.c:315–372`
  still schedules notification and registration work outside the freezer.
  Compare the [PMIC GLINK notification series](https://lore.landau.one/lkml/20261213165330.1850-1-tvlad744%40gmail.com/T/)
  with the [earlier design and rationale](https://kernelthread.org/t/20261022164151.592-1-tvlad744%40gmail.com).
  Reconcile overlapping UCSI cleanup. Test notifications arriving during
  freeze, service DOWN/UP, outstanding replies and unplug before thaw. Keep
  responses needed by synchronous waiters deliverable.
- All four boots reported a supplier link failure for connector 1. The
  retimer subsequently bound. Trace the firmware graph and runtime PM
  ordering before treating this as harmless or assuming absent hardware.
  Duplicate altmode SVID reports are a separate firmware symptom.
- `dwc3-qcom.c:425–477,690–722,813–864` retries unbound controllers using
  driver-wide delayed work and polls for late four-lane DP. The retry uses
  ordinary delayed work while the mux watcher is freezable. The detached
  reprobe job holds a device reference. Check pending retry and reprobe
  ownership across removal and suspend. Confirm the actual mux transition
  before reprobe. Allocation failure currently ends the watcher.
- `phy-qcom-qmp-combo.c` latches USB2 bypass during validation. The test
  boot switched to UTMI after DP claimed the lanes. An empty second port
  remained deferred on the fallback. Test both ports and orientations with
  empty boot → first insertion, DP-only → USB3, dock power changes and a
  separate USB keyboard. Check negotiated speed, wake IRQ rate and DP link
  independently. The board currently forces host mode on both controllers.
- p11 adds two aggregate-NoC clocks to `usb@a600000`. The pinned
  `qcom,snps-dwc3.yaml` caps both the general list and the X1 branch at
  nine. Model the ordered eleven-clock case narrowly and retain existing
  nine-clock users. Validate the binding and sibling DTs. USB4 is explicitly
  disabled by `ps883x.c` on this platform and `CONFIG_USB4` is off. A
  SuperSpeed result gives no USB4 tunneling coverage.

## DSP startup, sound and sensors

**CDSP startup.** The original helper treated every non-offline CDSP
state as success, continued after the ADSP deadline and masked failed writes
with the final echo. The [updated helper](../userspace/pz13-cdsp-start.sh)
checks both states within one deadline and propagates failures.
The test kernel disables early CDSP auto-boot. Image74 has
the older sequence. The installed sensor service orders itself after the
helper without requiring successful completion. Four helper invocations
appeared early in the December test boot.

| [Simulated startup](../tests/test_cdsp_start.py) | Original helper | Updated helper |
| --- | --- | --- |
| ADSP never running and CDSP offline | Attempts start, exits 0 | Deadline, no start, failure |
| ADSP running and CDSP crashed | Exits 0 | Report state and fail |
| ADSP running and start write fails | Exits 0 | Propagate failure |
| CDSP remains offline after a write | Reports success | Times out after one start |
| CDSP already running | Reports success | Reports success without starting it again |
| Missing state file | Inconsistent | Fails |

Define which sensor functions
really depend on CDSP. Preserve ADSP-only functionality where possible.
Review [FastRPC lifetime during teardown](https://lore.kernel.org/r/CAEKsbxKYQzZNjzYvpCptTtgz7=+hxA0sQJU5tU06=ivTCLTo+g@mail.gmail.com)
against `drivers/misc/fastrpc.c:907,2671–2716`. A failed endpoint creation
returning -12 is insufficient evidence of general memory exhaustion. Avoid
resetting a DSP under active mappings.

### Speaker and microphone measurements

**Where the speaker paths still differ, December 24.** The Windows
reference comes from running the ASUS software in emulation. The
tested Linux path uses stock PipeWire and a private driver. Image74
still uses the earlier four-slot EQ and digital peak limiter.

| Stage | ASUS reference | Linux stereo experiment |
| --- | --- | --- |
| Player and mix | Per-stream processing, then Music on the mix | With adaptive tone enabled, [one filter](../userspace/README.md#stereo-music-filter-for-isolated-testing) applies both stages to the mix. Two simultaneous players share the dynamics. |
| User volume | [DSP volume control](build-validation.md#windows-speaker-volume-from-the-driver-to-the-dsp) | PipeWire adjusts the program after Music. The sensing signal is added downstream. |
| Speaker protection | Qualcomm processor uses supply, voltage and current feedback | [Onboard DSP](build-validation.md#stock-pipewire-through-the-onboard-speaker-processor) with a separate diagnostic input limit. The driver owns the feedback paths. |
| Gain and drive | [Codec setup](build-validation.md#windows-speaker-startup-and-battery-limiting) enables battery limiting and leaves the amplifier gain override clear in replay | Linux selects register gain on unmute. The [compander and boost timing](build-validation.md#reading-both-timing-banks-on-the-pz13) also differ on Image74. |

The last stage can change the result even with the same digital
samples. In the [moving-speaker simulation](build-validation.md#current-feedback-with-a-moving-speaker),
both full-volume renders reached about 76% of the modeled travel
budget with the observed gain reduction and about 110% without it.
These figures depend on the assumed gain at the load. They are
neither measured excursion nor a safe volume setting.

#### Initial measurements

On December 19, private kernel AO exposed one four-channel speaker sink
with positions `FL AUX0 FR AUX1` and a stereo source using DMIC0 and DMIC1.
Both PA controls displayed [−6 dB](build-validation.md#comparing-the-pa-control-with-the-physical-gain-readings)
and both VA decimators displayed +16 dB. An
isolated PipeWire null sink with this channel map received stereo music
on slots 0 and 2 separately. Mono music and mono notifications reached
both slots equally. This tests software routing before the hardware.

The tablet and a MacBook Pro faced each other on a desk. Each device
played stepped tones from 240 Hz to 8 kHz into the other device's built-in
microphone. Moving the Mac sideways by about a hand's width gave a second
measurement. The numbers include the room, desk and Mac audio processing.
Use them for comparison only. No microphone recordings were saved.

| PZ13 output measured at the Mac | Original position | Shifted |
|---|---:|---:|
| Left 500 Hz above median of 16 bands | 19.3 dB | 22.0 dB |
| Right 500 Hz above median of 16 bands | 9.0 dB | 11.7 dB |
| 1 kHz, same polarity minus opposite polarity | −22.1 dB | +4.0 dB |

Both speakers responded. At both positions 500 Hz was the strongest
sampled band on each side. The 1 kHz cancellation changed with position.
Avoid boosting that dip or reversing polarity based on this test. A
temporary PipeWire `bq_peaking` filter at 500 Hz, Q 2.5, gain −4.5 dB
measured −4.46 dB on both channels and −0.31 dB at 250 Hz and 1 kHz
in the isolated graph. The first listening test used synthesized speech
and instruments. Both samples sounded poor to the listener, leaving the
source quality in doubt. Keep PA limits unchanged.

The [ASUS HT5306QA downloads](https://www.asus.com/laptops/for-creators/proart/proart-pz13-ht5306/helpdesk_download/?model2Name=HT5306QA)
include Dolby Atmos V9.814.718.49. Its internal speaker XML for subsystem
`1EA31043` specifies two front speakers at 48 kHz. Tuning revision 29
enables the following parametric EQ on both channels.

| Profile | 550 Hz | 4410 Hz |
|---|---|---|
| Voice | −5 dB, Q 5 | +4 dB, Q 5 |
| Music | −5 dB, Q 3 | +4 dB, Q 5 |

The 550 Hz cut agrees with the general region of the measured peak.
The stepped tones cannot resolve its exact frequency or width. Both
profiles also enable a multiband optimizer and distortion regulation.
Music enables a multiband compressor. The Qualcomm V1.311.7800.0
calibration database header explicitly names ASUS HT5306. The later
[speaker calibration analysis](#speaker-assembly-selection-in-windows)
identifies the stereo parameters. Package settings alone do not establish
which processing runs during Windows playback.

For a second listening comparison, use [Wesley Scott's narration of
The Flight of the Kingfisher](https://wesleyscottvo.com/demos/) from
6.36 s for 11.28 s and [Tom Larson's Mixotic 186](https://www.mixotic.net/dj-set-download/deep-tech-deep-house/186)
from 12:09 for 16 s. Playback completed on the MacBook and then on the
tablet without added EQ, followed by the tablet with just the two filters
above rendered into each excerpt. Each excerpt was matched to −24 LUFS
before playback, with true peaks below −10 dBTP. Acoustic loudness was
not matched across devices. The listener preferred the two-filter EQ.

#### Real-time speaker trial

PipeWire 1.6.2 on AO included the builtin and LADSPA filter backends.
For each excerpt the tablet first played the two-filter reference, then
processed the original through a temporary stereo [filter chain](https://docs.pipewire.org/page_module_filter_chain.html).
Ubuntu's `zam-plugins` 4.2+ds-1build2 was extracted in RAM. Nothing
was installed. The following settings are listening candidates. The
optimizer entries suggest a contour but their gain scale is unverified.
Dolby's adaptive EQ, dialog detection and speaker protection were not
reproduced.

After a 108 Hz high-pass (Q 0.707) and the two profile filters above,
each channel used these additional peaking filters.

| Hz | Q | Voice gain (dB) | Music gain (dB) |
|---:|---:|---:|---:|
| 390 | 1.75 | −3.7 | −4.5 |
| 945 | 2 | −1.65 | −1.65 |
| 2850 | 1.8 | +2.2 | +1.45 |
| 8700 | 1.1 | +1.65 | +1.65 |

Voice used ZamCompX2 and music used ZaMultiCompX2 with crossovers at
745 Hz and 5200 Hz. Both used a 4 dB knee and zero compressor makeup.

| Band | Threshold (dB) | Ratio | Attack (ms) | Release (ms) |
|---|---:|---:|---:|---:|
| Voice, full range | −23 | 1.65 | 9 | 145 |
| Music, low | −24 | 2.2 | 5 | 170 |
| Music, middle | −24 | 1.5 | 14 | 150 |
| Music, high | −29 | 1.4 | 5 | 125 |

For these clips only, output trims were +1.48 dB for speech and +2.03 dB
for music. Music matching used a 220 Hz high-pass on the loudness meter
because deep bass dominated the full-band measurement. These trims are
unsafe to assume for arbitrary full-scale sources. Retain headroom and
leave amplifier limits unchanged.

In an isolated graph the same stream fed both the filter and a direct
path into separate channel pairs on one virtual sink. Direct samples
matched the source exactly. Impulse onset and maximum aligned to the
sample for both profiles. During playback on the built-in speakers,
[`pw-top`](https://docs.pipewire.org/page_man_pw-top_1.html) sampled
128 frames at 48 kHz (2.67 ms per cycle) and zero reported errors for
both paths. The largest sampled processing-node busy fraction was 0.05.
This excludes controller, game, DAC and acoustic latency. Performance
under sustained gaming load remains untested. The original sink and
volume were verified after teardown.

The listener heard an improvement in speech but found the compression
too strong. Keep the two-filter reference for future comparisons.

#### Single-profile speaker experiment

The next trial used one stereo chain at 48 kHz. There was no content
classification, crossover, compressor or lookahead. The design takes
inspiration from the ASUS tuning. It is an independent approximation.

| Filter | Hz | Q | Gain (dB) |
|---|---:|---:|---:|
| High-pass | 77 | 0.707 | — |
| Peak | 550 | 4 | −5 |
| Peak | 4410 | 5 | +4 |
| Peak | 940 | 2 | −1.35 |
| Peak | 2850 | 1.8 | +1.9 |
| Peak | 8600 | 1.05 | +1.25 |

After these PipeWire biquads a temporary LADSPA plugin compared
stereo-summed energy in a unity-peak 415 Hz band-pass (Q 1.65) with
energy above 215 Hz (second-order high-pass, Q 0.7071). Both estimates
used 100 ms exponential smoothing. For the energy ratio, add 1e−7 to
the denominator. Apply smoothstep from 0.23 to 0.70 and scale by 0.34.
Smooth that coefficient with 60 ms attack and 250 ms release, then
subtract that fraction of each channel's band-pass signal from its
input. The coefficient is shared to preserve stereo balance.

The isolated plugin cut steady 415 Hz tones by 3.61 dB at both −20
and −40 dBFS and left a steady 2400 Hz tone unchanged. On a virtual
sink both full excerpts passed the same direct-path and impulse checks
as the preceding trial. A single +0.35 dB test trim put the two
comparisons within 0.25 LU above 220 Hz. Full-band music levels
differed by 3.35 LU because of the high-pass. These are digital
measurements. The experiment has no peak limiter or speaker model.
Both live A/B pairs completed at 128 frames per cycle with zero
reported errors in the sampled PipeWire statistics.

#### Factory speaker curve and kick timing

The listener reported a strong attack followed by a dip. The last
custom filter has no compressor knee. Its adaptive band can still
change the balance as sound decays. Offline replay of its code and
the preceding biquads matched the virtual music capture to about
−101 dBFS RMS residual before the listening trim.

For the 16 s DJ excerpt, compare RMS at 50–160 ms after each kick
with the first 40 ms. Use 32 beat positions on a 123 BPM grid starting
0.44 s into the excerpt, rounded to 10 ms. After a second-order
220 Hz high-pass on the meter, the median paired change relative to
the earlier two-filter EQ was −2.65 dB with the compressors, −1.29 dB
with the custom chain and −1.09 dB with its adaptive stage bypassed.
The custom chain showed a larger drop on 31 of 32 beats. Full-band
the relative change was +0.33 dB. These results depend on the meter
bandwidth and include the changing spectrum of the recording. There
was no comparable broadband ducking in the custom filter's output.
No acoustic measurement was made of those beats.

Static analysis of the ARM64 DolbyAPOvlldp150 audio processing object in
the ASUS package linked the optimizer array to a 20-value-per-channel
conversion. The gain path normalizes by 2080 and uses approximately
21.5928 binary doublings per unit, consistent with 1/16 dB per step.
This is a strong inference for this build. It does not identify the
active Windows object or establish its exact frequency response.
The compressor group data contains six fields consistent with a band
boundary, threshold, slope, two timing controls and makeup. No separate
knee field was identified. Only Music enables that multiband stage
among the nine active profiles. Eight share the same 20 optimizer
values and two peaking filters. The off profile has no populated
speaker filters despite an enable flag. The ProArt settings inherit
an application profile switch that defaults to disabled.

##### Which speaker profiles does ASUS supply?

For the PZ13 internal stereo endpoint at 48 kHz, XML 3.7.1 tuning
revision 29 defines the following ten entries. The three personal
slots have identical starting values. The ASUS defaults hide the
Online Course button. A profile in the file does not establish
whether it appears in the Windows UI or was selected by a user.

| Profile | Adaptive EQ | Dialogue enhancement | Multiband compressor | Volume leveler | Boost from leveler calculation |
| --- | --- | --- | --- | --- | ---: |
| Music | Balanced | Off | On | Off | 0 dB |
| Dynamic | Balanced | On | Off | On | 6 dB |
| Movie | Off | On | Off | On | 6 dB |
| Game | Off | Off | Off | On | 6 dB |
| Voice | Off | On | Off | Off | 0 dB |
| Voice, Online Course | Off | On | Off | On | 4 dB |
| Personal 1, 2 and 3 | Off | On | Off | On | 6 dB |
| Off | Off | Off | Off | Off | 0 dB |

Only Dynamic enables the five content steering switches. These
operate within a profile, separately from switching by application.
The file also defines Detailed and Warm targets for the adaptive
equalizer. Both active uses of this equalizer start with Balanced.
Game enables the leveler with its amount set to zero. Its boost still
enters [the replayed calculation](build-validation.md#separating-windows-stream-processing-from-the-music-mix).
The final column describes one step before subsequent dynamics and
speaker protection. It cannot predict relative sound pressure.

The [Linux test filter](../userspace/README.md#stereo-music-filter-for-isolated-testing)
reproduces Music's mode processing. Its approximation of the adaptive
EQ is optional and starts disabled. The other rows describe ASUS
settings. The proposed [GNOME listening profile selector](../userspace/README.md#gnome-listening-profiles)
is a stretch goal after Music is ready for daily use.

**December 23 follow-up on speaker loudness.** For subsystem
`1EA31043`, the ASUS tuning XML names the ProArt operator settings.
Those import the ASUS defaults, which select Music for the internal
speaker with spatial audio both off and on. The generic application
defaults select Movie. Music enables the multiband compressor and
disables the volume leveler. The [stream processor replay](build-validation.md#separating-windows-stream-processing-from-the-music-mix)
shows that this disables the stored 6 dB `volmax-boost` in Music.
Its adaptive equalizer remains active in the numeric model.
Across all ten profiles the CP
pregain, postgain, calibration boost and system gain are zero. The
VLLDP postgain, system gain and peak level fields are zero as well.
The −7 dB trim came from the Linux EQ experiment. The package does
not establish which effects a Windows session enabled or the gain
at the amplifier terminals.

Those XML fields describe initial settings. The PZ13 operator
configuration enables volume feedback. The [ASUS service and Music
library replay](build-validation.md#music-dynamics-at-different-volume-settings)
shows how the master volume in dB updates `postgain` in units of
1/16 dB. This relaxes the regulator when listening quietly. At
unity the update is zero. Applying the endpoint attenuation twice
would give the wrong response.

In the [Windows driver and volume module replay](build-validation.md#windows-speaker-volume-from-the-driver-to-the-dsp),
the endpoint started at −6.059494 dB. Both channels reached unity
after an explicit 0 dB request. The starting value therefore cannot
be added to the Music curve as fixed attenuation. The [second
volume message](build-validation.md#windows-playback-modes-and-the-second-volume-message)
feeds a separate processor on the Media and Default routes. Both
factory configurations passed the samples through unchanged. The
communications branch has an extra processing stage. Selecting a
Windows audio mode and choosing a Dolby profile are separate steps.

The [mixer replay](build-validation.md#factory-mixer-and-speaker-headroom)
found a level-dependent ceiling ahead of speaker protection. At
full volume the untrimmed candidate through protection gained 4.6 LU
on the short speech sample relative to the model of the installed
EQ alone. Both music samples were within 0.3 LU of that baseline.
With [Music processing before the DSP](build-validation.md#music-profile-through-speaker-protection),
speech gained 4.8 LU at full volume while the two music excerpts
changed by at most 0.1 LU. At modeled half volume the gains ranged
from 0.7 to 5.9 LU. The [receive settings](build-validation.md#speaker-receive-gain-and-quiet-level-tracking)
also differ between Linux and the two driver records. The active
Windows master curve and [amplifier gain](#windows-speaker-gain-and-boost-requests)
remain unknown.

The [real-time Music implementation](build-validation.md#music-filter-without-the-fixed-trim)
uses the measured stereo processing in stock PipeWire. No desktop
service needs to classify content. The change in loudness depends
on how the signal drives each band, the peak cap and the downstream
speaker processor. Preserve the order of Music, user volume, then
speaker protection. Stacking the old EQ ahead of Music would apply
the trim and shape the frequency response twice.
With [simulated heat and supply changes](build-validation.md#matching-music-while-protection-reduces-output),
the change in each clip's energy from its own cool baseline agreed
within 0.014 dB between Linux and the Windows replay. This compares
two software inputs to the same protection code. The actual gain
after that code remains a separate question.

The [AudioReach table definitions](https://github.com/AudioReach/audioreach-graphservices/blob/master/acdb/inc/acdb_parser.h)
and [Linux module IDs](https://github.com/torvalds/linux/blob/master/sound/soc/qcom/qdsp6/audioreach.h)
identified 167 subgraphs in the HT5306 calibration database. Subgraph
`0xb0000001` contains a codec DMA sink, SAL limiter enabled, speaker
protection enabled and four mapped voltage/current sense channels.
These describe factory data. Neither OS was observed applying those
records. Do not transfer limiter or amplifier constants between stacks.

The fixed 48 kHz experiment fit 20 overlapping peaking filters to the
shared optimizer targets, then applied the 550 Hz and 4410 Hz filters.
It used 7 dB headroom, no dynamic processing and no profile switching.
On an isolated PZ13 PipeWire sink the measured response at all 22 test
frequencies was within 0.01 dB of the calculated Linux response.
Impulse onset and maximum aligned with the direct path. This checks
the approximation against its own targets. A Windows reference under
the same conditions is still missing. For the above kick comparison
the fixed version measured −0.92 dB relative to the two-filter EQ
with the 220 Hz meter and +0.01 dB full-band.
Both listening comparisons played to completion on the tablet using
the virtual sink output trimmed for these two clips only. Integrated
levels differed by at most 0.3 LU per pair. The original speaker sink,
volume and PA controls were verified after cleanup.

The listener reported a clear improvement with the factory-derived
curve and preferred EQ alone. Use the fixed 48 kHz, 22-filter curve
as the baseline for the built-in speakers across applications. Leave
the experimental compressor, adaptive resonance filter and automatic
profile switching disabled. Retain the 7 dB headroom for general use.
The loudness adjustment used for the two excerpts was specific to
those recordings.

The [persistent rule](../userspace/README.md#built-in-speaker-eq) was
tested on the tablet with WirePlumber 0.5.13 and PipeWire 1.6.2.
An isolated PipeWire server sent stereo tones to a four-channel ALSA
file PCM in RAM. Measuring after the filter put both active slots
within 0.05 dB of the calculated response at all 22 frequencies.
Slots 1 and 3 stayed silent. Five controls passed the same tones
within 0.05 dB of unity gain. These simulated USB, Bluetooth, headphones,
a different card and a different profile with the speaker node name.

After system-wide installation under `/etc` and a WirePlumber restart,
two seconds of silent playback on the real speaker sink activated one
graph with all 22 bands and trim on each of four channels at 48 kHz.
The default output, volume and both −6 dB PA controls were unchanged.
This checks graph activation. The earlier listening comparison used a
virtual sink and clip-specific loudness matching.

#### Microphone measurements

On capture, both tablet microphone channels detected the Mac sweeps.
The initial run peaked near full scale. On the timed repeat the first
non-silent samples on both channels at 320 ms peaked at −0.8 and −0.7
dBFS. Tones began around 660 ms and peaked at −35.4 and −35.5 dBFS.
DMIC2 was inactive.
The recorder returned 1 even on a virtual sample-count test. Both measured
stereo runs returned all 211200 frames at 48 kHz.

#### Microphone startup on AO

Repeated stereo S16_LE capture at 48 kHz on the tablet isolated a
full-scale startup transient. Cold means opening a suspended source,
warm means immediately reopening the idle source. The table gives the
peak across both channels in the first 650 ms. The soft test tones
played only after 800 ms on the warm run. No audio was saved.

| Capture | First sample above 4 counts | Peak dBFS | Last sample above −20 dBFS |
|---|---:|---:|---:|
| PipeWire cold 1 | 320 ms | ≈0 | 327.83 ms |
| PipeWire warm | 0 ms | −47.83 | None |
| PipeWire cold 2 | 320 ms | ≈0 | 326.71 ms |
| ALSA hardware after suspend | 0 ms | ≈0 | 10.02 ms |

All three PipeWire reads again returned the requested frame counts
with exit 1. Direct ALSA returned 48000 frames with exit 0. The warm
tone peaked at −27.86 and −29.98 dBFS. The final 200 ms of each cold
recording measured about −62 to −61 dBFS RMS. The capture PCM closed
after the test. Both digital gain controls remained at +16 dB.

Direct ALSA reproduced the spike without PipeWire. Trace mic bias,
clock start, decimator mute and first valid DMA frames before applying
gain control or noise suppression. In `lpass-va-macro.c` the pre-power
callback has a mute comment without a corresponding write. A separate
`va_macro_digital_mute()` callback controls mute. Check their timing
before attributing the spike to either. Verify any fix on both channels
across cold and warm opens, including speech onset. Discarding 320 ms
would lose valid warm audio and still expose the cold transient.

The [PipeWire workaround](../userspace/README.md#built-in-microphone-and-pz13-voice)
starts its short fade sequence on signal arrival. Two installed cold
captures returned 57,600 frames each. Peaks were −43.11/−44.03 and
−37.46/−36.58 dBFS. A warm capture returned 105,600 frames with no
320 ms gap and tone peaks of −28.21/−30.34 dBFS. As before, the bounded
recorder exited 1 despite complete frame counts. Direct ALSA still
needs a driver-level fix. Speech onset has not been assessed.

During a five-second simultaneous comparison, the mono voice filter
lowered two quiet half-second windows from −66.8 and −67.8 dBFS RMS to
−79.4 and −82.2. Sweep levels stayed within about 1 dB of the stereo
average. This measures noise attenuation, not speech quality. A separate
echo-cancellation experiment opened capture on speaker playback alone
and was dropped. The passive voice input initially disappeared if the
card probed late. Keeping its targeted capture stream waiting fixed
that race in an isolated graph. After service restart a PulseAudio
client saw the stereo and mono sources at 48 kHz. The installed voice
source returned 72,000 frames with 50,090 nonzero samples. Capture
closed at idle and stayed closed during a speaker-only playback test.

For a digital check, mix the earlier narration to mono and add white
noise at −50 dBFS RMS. The 1–11 s window went from −26.15 to −26.36 dBFS
RMS. The 12.2–12.95 s pause went from −50.03 to −64.72 dBFS. Peak
cross-correlation lag was 808 samples (16.83 ms) for speech and 814 for
broadband noise. This includes the 480-sample frame buffer and excludes
hardware and graph scheduling. The initial configuration reported no
extra graph delay. The final LADSPA latency port reported 808 samples
above stereo on both an isolated graph and the desktop. The second
72,000-frame capture had 48,667 nonzero samples and again closed at idle.

**Direct hardware timing.** With stereo S16_LE at 48 kHz, open the PCM,
set parameters with an 80 ms buffer, verify PREPARED, wait, then call
`snd_pcm_start`. Four 300 ms captures with waits of 0, 40, 20 and 0 ms
gave first-10-ms peaks of approximately 0, −47.4, −36.6 and 0 dBFS.
The public driver candidate waits 40–41 ms once after unmuting active
decimators on this board. This is an earlier point than the userspace
wait. See the [direct retest](#microphone-validation-on-mic1219).

#### Factory microphone routing

The Qualcomm QCASD extension for subsystem `1EA31043` describes three
16-bit channels at 48 kHz, mask 7. The declared
[array coordinates](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ksmedia/ns-ksmedia-ksaudio_microphone_coordinates)
have Y positions −25, +25 and −135 mm, with X and Z zero. Verify acoustic
delay and physical ordering before using these distances for beamforming.
The nominal default volume decodes to +16 dB in signed 16.16 units.
Equal numbers do not establish identical gain staging.

Default, Communications and Speech each declare six mode effects.
[Windows SDK identifiers](https://github.com/microsoft/win32metadata/blob/main/generation/WinSDK/RecompiledIdlHeaders/shared/ksmedia.h)
identify constant-tone removal, noise suppression, dynamic range
compression, acoustic echo cancellation and automatic gain control.
The sixth identifier is unresolved. RAW lists no mode effects. These
declarations give no thresholds, active signal order or proof of execution.
The matched Dolby extension registers playback endpoints only.

In the HT5306 ACDB, tag `0x04010004` has 48 kHz, 16-bit, three-channel
records for subgraphs `0xb000001f` and `0xb0000064`. Both use interface
type 1, index 4, mask 7. The corresponding driver table entries for
device keys 5 and 16 and three channels both pair indices 2, 1, 0 with
slots 0, 1, 2. Their physical interpretation needs testing.
The installed topology identifies type 1, index 4 as `TX_CODEC_DMA_TX_3`.
Both TX mixers were off. The only active capture route was MultiMedia4
through `VA_CODEC_DMA_TX_0` (type 3, index 1) with DMIC0 and DMIC1.
The live device tree has a VA capture link and no matching TX link.
On AO, selecting DMIC0, DMIC2 and DMIC3 in VA slot 0 in turn produced
−39.04, −7.46 and −7.42 dBFS at 675 Hz from the tablet speakers.
With an independent laptop source, DMIC2 and DMIC3 had matching levels
and phase to measurement precision at 600, 1200, 2400 and 4200 Hz,
despite differing samples. Do not count them as two independent mics.
DMIC2 and DMIC1 differed at 600 Hz (−40.57 vs −46.66 dBFS) and
2400 Hz (−60.89 vs −43.81 dBFS).

With DEC2 routed to DMIC2 and enabled on VA AIF1, a 48 kHz four-channel
hardware capture gave 93,823 and 93,884 nonzero samples in the first
two slots and zero in both additional slots out of 96,000 apiece.
DEC2 retained its 0 dB setting and DEC0/1 retained +16 dB. All temporary
routes were restored. DMIC2 can deliver signal through a working slot.

**DEC3 follow-up on AO.** Both DPCM endpoints reported four channels
at 48 kHz. With DEC2 active, DAPM showed power on and its control
register matched DEC0/1 (0x24). Replacing DMIC2 with the known-good
DMIC0 on DEC2 still gave zeros in both extra slots. Enabling DEC3
produced samples in the third slot. With DEC2 off and DMIC2 on DEC3
the three live channels had 92,359, 92,581 and 83,155 nonzero samples
out of 96,000. Correlation of channels one and three after settling
was 0.06. With DMIC0 routed to both it rose to 0.96.

The [opt-in ALSA profile](../userspace/README.md#optional-three-channel-alsa-capture)
returned 48,000 frames with 46,175, 46,001 and 41,298 nonzero samples.
The mixer returned to stereo after close. This demonstrates three
simultaneous inputs using four physical slots. It does not identify
the physical capsules, validate native three-slot DMA or reproduce the
factory TX path. The third mic's much stronger response to local speakers
is a reason to keep it out of the default voice mix.

#### Microphone validation on mic1219

On one watched boot of the [public audio build](build-validation.md#december-19-2026-microphone-test-kernel),
four 300 ms stereo captures from hardware PCM 3 used the same 80 ms
buffer with a one-second gap between trials. There was no application
delay or software filter. The louder channel in the first 10 ms peaked
at −45.8, −47.6, −46.8 and −45.4 dBFS. Neither channel clipped in the
first 100 ms. These four trials preceded the lid test below.

With DMIC2 on DEC2 both DPCM endpoints reported three channels. At
48 kHz the channels returned 94,325, 94,434 and 88,530 nonzero samples
out of 96,000 each. In separate one-second trials, correlation of channels
one and three over the last half second was 0.9916 with DMIC0 on both
and −0.0052 with DMIC2 on DEC2. This distinguishes the third signal
from a duplicate of the first. Capsule positions and the factory TX
path remain unverified. Both [ALSA profiles](../userspace/README.md#optional-three-channel-alsa-capture)
returned 48,000 frames with three live channels and restored the mixer
on close. Stereo remained the desktop default.

The installed speaker EQ passed soft 720 Hz left and 1080 Hz right
tones. Simultaneous stereo and PZ13 Voice captures each returned
144,000 frames at 48 kHz. All channels detected both tones. Peak
absolute sample counts were 391 and 270 for stereo and 248 for mono.
Capture closed afterwards. Neither PA control changed from −6 dB.
Only measurements were retained.

Both WirePlumber processes loaded the ALSA retry library. At 8.67 s
the kernel logged a missing playback backend for MultiMedia1. Playback
via MultiMedia2 worked. The cause of the earlier warning remains open.

#### Lid wake and microphones on mic1219

On December 19 the validation inhibitor was released at the Ubuntu
greeter. The keyboard was attached and the tablet was on battery.
Only the keyboard USB controller was active. Closing the lid triggered
s2idle via the normal desktop policy. Opening it woke the display.
Wake IRQ 244 mapped to GPIO 92, the lid switch. No test timer was armed.
The boot ID stayed the same and suspend statistics advanced from 0/0
to 1/0 successes/failures.

The wall-clock interval between PM entry and exit was 117.284 s,
including preparation and recovery. DDR D4, AOSD and CXSD stayed at
zero. This build lacks AO's system sleep states, clock changes, USB
registration ordering fix and host state-loss checks. This trial gives
no evidence of deep residency or charger-triggered USB recovery.

The keyboard and touchpad re-enumerated. No SMMU fault was logged.
NetworkManager reported global connectivity 16.73 s after PM exit
and an 8 MiB synthetic transfer passed its checksum. The ath12k large
QMI allocation warning recurred. PipeWire and WirePlumber kept their
process IDs. The first post-wake desktop test detected both tones,
with stereo peaks of 240 and 251 and Voice peak 147 on the signed
16-bit scale. No channel clipped. A subsequent raw stereo start peaked
at −45.5 dBFS in the first 10 ms without an application delay.

Native three-channel capture returned 144,000 frames at 48 kHz.
All three inputs detected both tones. For 720 Hz the peaks were
−47.5, −49.4 and −29.1 dBFS. For 1080 Hz they were −46.2, −49.2
and −40.4 dBFS. The third mic again picked up more local speaker
output. Capture closed, DEC2 switched off, MUX2 returned to ZERO
and stereo remained the default. Only measurements were retained.

#### Speaker protection on AO

The installed PZ13 topology matched the decompressed X1E001DE DEVKIT
topology on the tablet byte for byte. Neither the speaker protection
nor VI feedback module ID was present. Both VISENSE switches and both
WSA VI mixer routes were off. UCM explicitly disables sensing and fixes
both PA controls at −6 dB. This leaves the safe output ceiling unknown.
The fixed EQ trim provides digital headroom only. Keep the PA controls
unchanged pending verified feedback routing, model data and per-speaker
resistance and temperature calibration as described in the
[AudioReach protection proposal](https://lists.openwall.net/linux-kernel/2026/11/22/840).

#### Speaker protection on merge1219

**Read-only check after two lid wakes, December 19.** Both WSA884x amps
were attached. Each PA read 2 (−6 dB). Both VISENSE switches and both
WSA VI mixer routes were off at idle. The installed PZ13 HiFi profile
also explicitly sets VISENSE off when enabling the speakers. The WSA
macro registers a feedback interface, but the pinned WSA884x driver
provides playback only and the [board link](../kernel/dts/x1p42100-asus-proart-pz13.dts#L1559)
connects only playback. The installed 29,496-byte topology still matches
the DEVKIT file. None of the 15 installed X1E topology candidates contained
either protection module ID as a little-endian word. An amplifier switch
alone cannot establish this feedback loop.

**DSP and factory data.** The running ADSP reports the board-specific
`qcadsp8380.mbn` path. The installed file matched the inspected ASUS
firmware by SHA-256. It contains adjacent module table entries consistent
with SP and SP_VI and diagnostic strings for version 5 of both. The boot
archive lists the same audio filenames and sizes. These checks do not
prove which modules the DSP will accept at runtime.

The HT5306 ACDB speaker subgraph `0xb0000001` pairs playback protection
(`0x070010e2`) with voltage/current feedback (`0x070010e3`) through control
intent `0x08001204`. Its two-speaker option maps V1, I1, V2, I2 and offers
8 kHz, 32-bit WSA TX0 feedback. This matches the proposed Linux interface.
ASUS also describes a separate 24 kHz TX2 path to `0x070010e4`, the
[CPS data router](#dsp-behavior-when-speaker-feedback-stops). Whether
this board requires it remains unresolved. The database describes
available routes. We did not trace Windows selecting them during playback.

Compared the tagged ASUS settings with the two-speaker
[SP](https://github.com/Srinivas-Kandagatla/audioreach-topology/blob/b94d118dff5f334b8633338268ccf148a482b1d2/audioreach/module_speaker_protection_2spkr.m4)
and [VI](https://github.com/Srinivas-Kandagatla/audioreach-topology/blob/b94d118dff5f334b8633338268ccf148a482b1d2/audioreach/module_speaker_protection_vi_2spkr.m4)
reference files. Match by parameter ID, compare the declared payload
without padding and count omitted short payloads as zero as in patch 16.

| Module | ASUS records | Reference records | Identical payloads |
| --- | ---: | ---: | ---: |
| SP, 48 kHz, 24-bit, two channels | 18 | 17 | 7 |
| VI, two speakers | 9 | 9 | 6 |

Switching the ASUS tag to 16-bit stereo also gave seven SP matches.
Neither four-channel variant matched. VI parameter `0x08001384` differed
in 408 of 1,044 bytes. SP parameter `0x0800150b` had no reference record.
Do not transplant another board's model. The rated-temperature parameter
matches, but provides no individual coil measurements. The ACDB contained
none of the explicit R0/T0 or calibration-result IDs `0x080011f5`,
`0x080011f8` and `0x0800150f`. The [Windows service stores the measured
pairs separately](#windows-speaker-calibration). The [public VI header](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h)
describes these parameter IDs for a different module revision. It cannot
establish full compatibility with the board firmware.

**Porting check.** The pinned AudioReach source already recognizes both
module IDs. Qualcomm's [December 16 v6 series](https://lore-kernel.gnuweeb.org/linux-sound/20261216080323.19893-1-srinivas.kandagatla%40oss.qualcomm.com/)
adds paired capture during playback, control links, static parameters,
temperature reporting and calibration handling. An ordered trial of
`git apply --reject` in disposable source subsets reported rejected hunks
in patches 1, 2, 4, 7, 8, 9, 11, 14, 19, 21 and 22, both on the manifest
commit and with the PZ13 sound hunks applied. Later rejects may depend
on earlier ones. The example board patches do not target the PZ13.
No kernel was built or deployed for this check.

First verify the board's SoundWire ports and the relationship between
four PCM slots and two physical amps. Port the paired link and validate
the PZ13 graph offline with sensing disabled by default. Before any gain
change, verify feedback polarity and channel assignment, valid resistance
and reference temperature per speaker, protection status after reopen
and lid wake, and safe fallback if feedback fails. No calibration, stress
test or new output limit was attempted.

#### Speaker protection failure checks

**Decision on December 19.** Do not enable the proposed protection path
on this tablet yet. The [v6 patches](https://lore-kernel.gnuweeb.org/linux-sound/179751692501.3796708.6961898604961400160.robh%40kernel.org/T/)
do not establish that the speakers will be muted or limited if a
prerequisite is missing. The Windows response to loss of live feedback
remains unknown.

An isolated C test on the Mac compiled the v6 codec feedback setup and
temperature reader with stubbed SoundWire and thermal calls. It exercised
the calibration cache update and normal-mode channel checks separately.
These are observations about driver branches, with no DSP or speaker attached.

| Simulated condition | Observed result |
| --- | --- |
| VISENSE off in patch 7 | Setup returned success without adding the amplifier to the feedback stream. With sensing on, it called the SoundWire helper once. |
| Empty cache in patch 15 | Normal-mode setup returned success before sending calibration. A one-speaker cache for a two-speaker graph returned an error. |
| Successful resistance result, failed temperature read in patch 19 | With 23 °C left and 25 °C right, the cache held both values. Returning `-ENODATA` on the right changed its cached value to 0 °C. The two-speaker count check still passed. |

Patch 9 can report an unavailable temperature while the amp is on and
no previous sample exists. The pinned kernel's `thermal_zone_get_temp()`
converts an invalid reading to `-ENODATA`. Preserve validity separately
from the numeric temperature. A genuine 0 °C reading and a missing one
otherwise look identical. Before hardware trials, require both feedback
channels and a complete, valid calibration for normal protected playback.
Test loss of either channel and stale state after DSP restart and resume
with a simulated load first. The checks above cannot establish how the
firmware responds to missing data or what drive level is safe.

#### Windows speaker calibration

The October 15 Windows capture identifies the active Qualcomm Audio DSP
and Calibration Manager as `qcadcm8380.sys` (INF 1.0.4157.4500). Its state
under `HKLM\SYSTEM\CurrentControlSet\Services\qcadcm\State\SpeakerProtectionInfo`
showed two channels and `UseCalibR0T0=1`. Each numbered subkey had a
resistance (`R0CalQ24`, divide by 2²⁴ for ohms) and its reference temperature
(`T0CalQ6`, divide by 64 for °C). Treat these pairs as specific to the
installed speakers. The snapshot does not date the calibration or identify
the physical sides. Keep the values out of shared configurations.

The installed driver reads those fields and builds parameter `0x080011f5`
for VI tag `0x0401000b` with eight bytes per channel. Its normal-mode
selector in `0x080011f4` is zero for a nonzero use-calibration flag and
one for a zero flag. That agrees with the [VI interface](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L189-L194)
selection of calibrated or backup values. The Windows miniport extension
specifies a 180-second cooldown and disables quick calibration.

The [comparison against listening measurements](build-validation.md#testing-the-saved-windows-speaker-references)
favors the saved pairs in registry order. Setting the selector alone
was insufficient. The generic test pairs changed estimated temperatures
and suppressed thermal gain reduction in three simulated cases, even
though the cool output matched sample for sample. Verify the two pairs
on each start and after DSP restart. Do not ship this unit's pairs.
With simulated inputs on the tablet, the [disconnected DSP
graph](build-validation.md#distinguishing-the-two-speaker-references-on-the-dsp)
reproduced the saved-pair prediction, including both thermal
transitions and recovery. This establishes effective use in that
graph. The live route still needs separate verification.

The [two-speaker reference topology](https://github.com/Srinivas-Kandagatla/audioreach-topology/blob/b94d118dff5f334b8633338268ccf148a482b1d2/audioreach/module_speaker_protection_vi_2spkr.m4)
identifies `0x08001535` as a 108-byte thermal record. Its layout yields
two distinct backup resistance values at 25 °C in both the default and
two-speaker ASUS records. The calibration timing fields match the
reference, while its backup values differ. The public header uses another
dynamic parameter ID, so this layout remains an inference.

An isolated test of the v6 patch 15 setter with locking and logging stubbed
accepted both Windows pairs without changing their fixed-point values and
rejected a synthetic 81 °C input. The proposed normal-mode code leaves
the selection fields zero in a zero-filled packet even with an empty
calibration cache. Verify explicit selection, physical channel mapping
and DSP acceptance before reuse. Backup calibration cannot establish
protection when voltage or current sensing fails.

#### Speaker assembly selection in Windows

**December 21, offline.** The ASUS Qualcomm V1.311.7800.0 package
supplies one stereo protection model for the captured HT5306QA hardware
ID. In `qcacsp_crd8380.inf`, `ADSP\VEN_QCOM&DEV_0C22&SUBSYS_1EA31043`
selects `Extension_Device`. The first two `AcbdFilePath` entries point
to `acdb_cal.acdb` and `workspaceFile.qwsp`. Both matched the tablet's
Windows copies byte for byte. Entries 3–20 are empty.

Across 167 ACDB subgraphs, only `0xb0000001` contains the playback
protection, feedback and CPS router modules. Its base row has no selection
keys. The playback tag selects by sample width (16 or 24 bits) and
channel count (2 or 4). The feedback tag selects by count alone. No
global calibration entry replaces these parameters. After applying the
stereo tags, the 28 payloads across those modules differ between widths
only at the width byte of `0x080011e8`. Both
[travel targets](#travel-reserved-by-the-factory-limiter) occur together
in the same 988-byte stereo parameter `0x08001532`.

Neither [service part number](speaker-validation.md#parts-and-limits)
selects a separate profile in this path. Windows can still apply the
[individual calibration pairs](#windows-speaker-calibration) above.
The installed assembly is unidentified. No second unit with a known
assembly or Windows runtime trace establishes identical behavior across
revisions. Until the channel mapping is known, the offline model
[checks both assignments](build-validation.md#speaker-travel-with-uncertain-record-order).

#### How Windows pairs resistance and temperature

**December 20, offline.** Windows saves the two arrays by position.
The numbered records alone cannot identify the physical speakers.
The installed driver copies show where the identity information ends.

1. In `qcaucd8380.sys`, query `0x401` walks the codec table and appends
   an internal ID and a temperature for each successful measurement
   (RVAs `0x26ccc`, `0x273ac`). The wrapper for request 11 rejects a
   failed query. On success it returns a count and copies only the
   temperatures, in order, into a 36-byte reply (`0x4de88–0x4df3c`).
2. In `qcaudminiport8380.sys`, the caller clears the temperature slots
   before the request. On success its copy loop uses the configured
   count, without reloading the reply count (`0x95e18–0x95ea4`).
   The separate DSP success callback copies the resistance count and
   values in event order (`0x8d4cc–0x8d510`).
3. The miniport passes a 52-byte block to command `0x1b` at `0x8ddb4`.
   In `qcadcm8380.sys` the registry writer uses that resistance count.
   For index *i* it reads resistance at byte `4 + 4*i` and temperature
   at byte `36 + 2*i` (`0x76224–0x76264`). No ID accompanies either.

In an [offline replay](build-validation.md#speaker-calibration-copy-loops)
exchanging the temperature entries alone left both resistances in place.
A successful reply containing only the second reading moved it into
slot zero and left the other temperature at zero.

**When a short reply can succeed.** In the codec query, a measurement
error skips the append and sets the running status to −12 (`0x273ac`,
`0x273d4`). The next table lookup overwrites that status before testing
whether the device is eligible (`0x26cfc–0x26d34`). The exit combines
the current status with cleanup (`0x27424`). In a [model of these
branches](build-validation.md#temperature-errors-and-speaker-pairing),
a good second reading masked a failed first one. A failed last reading
remained an error unless another successful lookup followed. This
depends on table order and the other calls succeeding. We have no trace
of it occurring on this tablet. Both saved temperatures were nonzero.

For Linux, check count and one fresh reading per expected amplifier ID
before removing IDs. Reject duplicates, missing entries and a changed
map. Zero is a possible temperature, so testing the value cannot replace
checking that the reading arrived. The [playback mapping](#speaker-channel-identities)
does not establish the order of the two saved resistance references.

#### Does registration order change the calibration?

**December 20, offline.** The codec can assign a stable ID to each
speaker while storing the temperatures in either order. On the
first-bus WSA884x path in `qcaucd8380.sys`, the low nibble of the
SoundWire address selects the speaker index (RVAs `0x31638–0x316a4`).
The codec builds internal IDs `0x2005` and `0x2006` for indices 0 and 1
(`0x21ab0–0x21afc`). These table IDs are distinct from the
[route IDs](#speaker-channel-identities).

For a new entry, the caller looks up a null context (`0x21948–0x2197c`).
Starting at slot 1, the lookup finds the first matching context and
then the first matching row ID at or above that slot. In clean tables
the empty entries have ID zero. In [both insertion orders](build-validation.md#codec-registration-and-calibration-order)
the first speaker took the earlier vacant row. With successful reads
the first temperature followed that row, even when it belonged to
speaker 1. This leaves open whether the bus always calls back in the
same order on this tablet. It also leaves the DSP resistance event
order independent of this test.

Repeated the [single hot speaker simulation](#per-speaker-calibration-and-temperature-errors)
with just one field exchanged between records. Each column below
represents a separate run with one modeled speaker at 100 °C and the
other at 25 °C. Output change is relative to the cool control window.

| Fields exchanged | Left hot, estimate | Right hot, estimate | Output change, left hot / right hot |
| --- | ---: | ---: | ---: |
| Neither | 99.66 °C | 100.74 °C | −12.00 / −12.00 dB |
| Reference temperature only | 100.00 °C | 100.40 °C | −12.00 / −12.00 dB |
| Reference resistance only | 78.30 °C | 123.55 °C | 0 / −12.00 dB |
| Both | 78.65 °C | 123.21 °C | 0 / −12.00 dB |

The resistance swap alone reproduced the missed reduction. The
temperature swap shifted estimates by about 0.34 °C for this snapshot,
enough to cross 90 °C in one boundary case. The next identity check
needs to connect each DSP resistance result to a known physical
feedback pair. The temperature table cannot supply that evidence.
The model assumes registry order when generating its inputs. It
cannot tell which order the factory actually measured.

#### Can a saved pair span two measurements?

**December 20, offline.** The Windows writer updates individual
values. In `qcadcm8380.sys`, both dispatchers for command `0x1b`
check for a 52-byte input and call `0x76160`. It writes the channel
count, then resistance and temperature for each numbered entry,
then sets `UseCalibR0T0` to one. A failed value write exits the loop.
This routine does not first clear an existing flag or roll back
earlier writes.

That distinction matters only under specific conditions. Command
`0x1c` checks the flag separately. A successful read of one lets
the miniport skip the calibration setup path (`0x8c4b8–0x8c5d8`).
In a [conditional overwrite model](build-validation.md#speaker-calibration-event-order-tests)
with the flag already set, three interruptions left a mix of old
and new fields that the normal-mode reader would select. With the
flag initially clear, none did. This assumes an overwrite actually
starts and each successful value write persists independently. We
have no evidence of an interrupted overwrite on the tablet. The
flag alone cannot establish the history of the saved values.

#### Windows speaker fault handling

Static inspection of the PZ13's installed Windows driver copies separates
three paths. No fault was induced. The DSP can act independently of host
notifications, and a branch in a driver does not establish that it ran.

**Feedback and calibration.** For per-speaker event `0x08001511`,
`qcadcm8380.sys` keeps the last non-success state across the reported
channels. Only the success path copies the new resistances into its cache.
States 6, 7 and 8 reach the client status path without that update.
The [VI definitions](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1544-L1552)
identify waiting for feedback, timeout and low feedback respectively.
These are calibration results. Neither this path nor the firmware's
missing-input log establishes what limits playback after live feedback
stops.

**DSP fault reports.** Windows subscribes conditionally to `0x0800138c`.
The [public diagnostics event](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1618-L1628)
uses `0x08001538`. The Windows parser logs temperature overshoot (4)
and continues. For DC (3) it calls a registered handler if present.
Failure is logged. Other conditions end the loop, so a leading zero
would skip a second condition in a two-entry report. The [public status
codes](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1515-L1520)
assign 0, 1 and 2 to OK, short and open. Actual event contents on this
board remain unknown.

The default and two-speaker ASUS `0x080011f6` records are both 44 bytes.
The word at byte offset 36 is zero in both, consistent with the [VI
DC detector](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L329-L335)
being disabled in those records. The Windows channel-count check reads
that record. No override was evident there. The codec queries the same
hardware-resource interface that exposes callback registration. Its
five direct dispatch sites use operations 3 through 7. Registration is
operation 8. Neither registration at runtime nor a DC shutdown has been
verified.

**Amplifier interrupts and temperature.** In `qcaucd8380.sys` (INF
1.0.4166.1200), the device ID matching the attached WSA884x selects a
separate interrupt path. The bit names below come from the [Qualcomm
Android codec table](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L193-L204).

| Status | Windows handler |
| --- | --- |
| First status byte, including overcurrent, warning transitions and watchdogs | Conditional trace calls, then common interrupt acknowledgement. No explicit gain change seen here. |
| Second byte, bit 1, amplifier power-up error | Reads state and error registers and pulses the state-machine control bit. The [Android handler](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L594-L625) also disables the amplifier first. That step was absent in this Windows branch. |
| Second byte, bit 0, undervoltage lockout | Writes the global amplifier enable bit. The handler then acknowledges both interrupt banks. |

The Windows temperature query reads two factory trim codes and checks
four further samples against the initial 10-bit reading. A difference
over 10 **ADC counts** in either direction takes the error path. Successful
conversion interpolates between the [−10 and 150 °C trim points](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L40-L41)
and stores the result in 1/64 °C units. Failed entries can be omitted
from the returned list of device IDs and temperatures. Preserve IDs and
require a complete pair. This measures the amplifier die. Speaker coil
temperature and the response to overheating require separate evidence.

#### Amplifier enable and watchdog order

The amplifier's PDM watchdog is separate from the Linux check for
missing voltage and current samples. Its enable bit alone cannot
establish whether output stops when the clock or data disappears.

In the same Windows codec image, setup requests PDM watchdog enable.
The selected power-on block programs interrupt masks before enabling
the power amplifier (PA). The off block requests PA disable first,
then masks and acknowledges both interrupt banks. Neither block
directly writes the watchdog control. The PDM and clock watchdog
branches (first byte, bits 5 and 6) each contain a conditional trace
call. This static check covers direct requests in those blocks.
It cannot establish the register state during playback.

The related Qualcomm Android driver requests [watchdog enable before
PA enable](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L1867-L1873)
and [PA disable before watchdog disable](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L1483-L1490).
Its [interrupt handlers](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L555-L578)
toggle the PDM watchdog on a PDM event and log a clock event.

In the pinned Linux codec, the playback trigger controls the PA.
The separate speaker power callback clears the watchdog and marks
the PA off in software without confirming that mute succeeded. After
reset, ascending register order also puts cached PA enable ahead of
watchdog enable. The [host replay](build-validation.md#amplifier-watchdog-order)
exercised both paths. An error from the power callback is logged by
DAPM and does not halt the sequence. A reliable cutoff still needs
independent evidence of the physical output state.

#### DSP behavior when speaker feedback stops

**Static check, December 19.** Matched the installed PZ13 ADSP image to
the local copy by SHA-256. Followed the module table through each
initializer to its processing entry point using LLVM 21's Hexagon
disassembler. The firmware ran no test code. No amplifier setting or
live feedback path was changed.

The ASUS stereo profiles for 16- and 24-bit playback request 1 ms
processing frames and feature mask `0x07` in `0x080011e8`. That agrees
with the [filter, thermal and excursion bits](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L208-L237)
and the processing branches in this firmware. The ACDB contains 15
occurrences of each of the following control links. The firmware's
receiver distinguishes the [two control intents](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L103-L105).

| Source in the ASUS graph | Intent to playback instance `0x411a` | Evidence |
| --- | --- | --- |
| VI `0x4121` | `0x08001204` | Supplies thermal and excursion data in two alternating buffers. |
| CPS `0x4123` | `0x08001537` | Module `0x070010e4` initializes the CPS data router. The receiver processes its data separately. |

With VI initialized, a zero length on the first input buffer takes a
logging branch and returns success before the normal feedback update.
This is different from a buffer full of zero-valued samples or one
missing channel. A successful update writes the older of the two slots
and publishes a counter one higher than the larger counter.

While the VI link stays connected, the receiver skips equal counters.
For unequal counters it selects the higher one and passes a well-formed
record to the thermal and excursion setters. The comparison uses the
two slots in the current call. It does not check the last consumed
counter. Missing link state or a null shared buffer skips that update.
The playback wrapper proceeds to its processing library without testing
the feedback helper's return value.

Checked the selection branches against the decoded instructions and
modeled stable counters without races or wraparound. Starting at
`(0, 0)` selected neither slot. Freezing after each of four updates
through `(3, 4)` selected the same last slot on all 1,000 modeled reads
per case. The next update selected the other slot. This tests the
selection rule only. It supplies no measured attenuation, timeout or
evidence of safe output with stale feedback.

**Inside the playback library.** The installed firmware hash still
matched on December 19. The thermal setter copies 12 bytes per speaker
and the excursion setter copies 36. Neither copy includes the shared
slot counter. The library receives the two arrays separately. In the
thermal routine a zero first word skips the new temperature and retains
the previous estimate, subject to bounds. A nonzero first word admits
the value at byte 8 to the update logic, including rate limiting under
some conditions. A repeated record can therefore follow the same path
as a fresh record with the same contents. A zero-length input to VI
does not itself send a cleared record.

Both ASUS stereo variants of `0x08001532` have a value of 2 at byte
124 and a speaker count of 2 at byte 280. Traced the setter to the
thermal routine's method selector. Method 2 includes a power estimate
from playback samples and a delayed correction, consistent with
[AudioReach's temperature control methods](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L955-L966).
This is part of normal processing. It can continue with a stale feedback
term. The [120 ms loop delay](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L278-L283)
in the static record describes alignment of the estimate with feedback.
No expiry check at that delay was found. The outer library call also
returns zero after its inner processing call without forwarding the
inner status. Neither continued estimation nor a successful call proves
safe attenuation. These observations cover the inspected paths only.

Treat a stalled producer as a separate failure from a disconnected
port. Require evidence of fresh data per amp and a bounded response to
loss before enabling protected playback. A bench test with a dummy
load should measure output while feedback freezes, disconnects or
loses one channel, then verify recovery with fresh data.

#### Feedback delivery inside the DSP

**December 20, [offline receiver tests](build-validation.md#speaker-control-link-emulation).**
The firmware's shared-memory reader returned success when disconnected,
when its buffer was absent and when both counters were equal. In each
case it skipped both updates. With a frozen pair of unequal counters
it continued copying the last records. Meanwhile the emulated VI
module kept producing new blocks and its packed monitor output matched
the synthetic sensor inputs throughout. Watching that output alone
would miss all four failures.

The thermal test changed one synthetic reading from 25 to 100 °C at
one second. With delivery intact, either side reduced both outputs by
12 dB. Interrupting delivery at the change left every output sample
equal to the cool control for the remaining three seconds. An invalid
thermal record ID also produced the cool output, even though the
reader returned an error and still copied the excursion data.

The excursion test used a 500 Hz input at 16,000 counts in software.
Starting with a disconnected link gave 7.38 dB more output than the
connected control. The same happened with a bad excursion ID despite
ongoing thermal updates. Freezing delivery **after** the first second
left the final level within 0.01 dB of the connected control. A
working limiter at one instant cannot confirm that updates continue.

At a 96-count input peak, four quiet tones gave identical output
samples with the link intact, disconnected, frozen after one second
or missing either kind of record. More quiet speaker checks with the
same profile cannot distinguish these cases in this model. The test
used no physical speakers and did not measure a Windows host response.

**December 22, both links.** In [paired replay](build-validation.md#both-feedback-links-at-the-speaker-processor)
the receiver kept copying thermal and excursion records while it
missed a full second of reduced supply voltage. With a 25 °C input
this left the louder channel 4.99–5.35 dB above the connected case.
The entire waveform matched the steady-supply control, including
when the link returned at the end of the dip. The loss was invisible
to a check based on VI delivery and the receiver's return value.

For a PZ13 driver, check both control declarations before opening the
speaker route. VI and CPS each use local port `0x80000000`. Their
peers on playback instance `0x411a` must be distinct, respectively
`0x80000000` and `0x80000001`, with the corresponding intents above.
The driver also needs independent evidence that playback receives
fresh records on each link. The installed PipeWire filter has no
access to these records, and direct ALSA clients can bypass it.

#### Does waiting in silence establish thermal protection?

**December 20, offline.** Fed the emulated playback output back into
the voltage and current processor through a [resistive model](build-validation.md#feeding-playback-output-back-to-the-sensor-model).
This lets the DSP generate its own pilot. There was no pilot during
digital silence. With identical sensor noise, a hot load and a cool
load produced identical records throughout the silent lead-in.

With a 1 kHz stereo tone and updates reaching playback, a single
simulated 100 °C load reduced both channels by about 12 dB by the
end of three seconds. The other side stayed at 25 °C. Times below
start at the first input tone and span both channel orders and
both sample widths.

| Initial silence | First estimate above 90 °C | First 25 ms window ending below −6 dB relative to the input tone |
| ---: | ---: | ---: |
| None | 128–134 ms | 468–472 ms |
| 500 ms | 75–77 ms | 554–562 ms |
| 720 ms | 74–78 ms | 567–573 ms |
| 1,500 ms | 72–75 ms | 616–620 ms |

After 720 ms of silence, withholding temperature updates while still
passing excursion records left every output sample equal to the
cool control. The voltage and current processor still reported
about 100 °C and both runs had a 40 Hz pilot. Stopping both updates
at the start of the tone had the same effect. Stopping them 120 ms
later left a 12 dB reduction at the end even though the records had
stopped arriving.

The silent wait checks the feedback transport. It cannot determine
how hot the speaker is before the first signal. Observing the pilot
or a previous reduction in level cannot establish continued delivery
to the limiter. These times describe a simulation with a fixed
resistance at each temperature. They set no safe delay for a real
speaker.

#### Pilot on the other speaker

The [direct stereo test](#native-stereo-eq-at-the-amplifiers) used a
path without the factory protection module. A 96-count limit on its
input cannot bound what the factory module sends to either amplifier.
In the [Hexagon replay](build-validation.md#pilot-output-on-a-silent-input-channel)
one input was zero throughout. Its output peaked at 327–328 counts
for **every** 240 ms pulse on the other input.

| Driven input | Driven output peak | Other output peak |
| --- | ---: | ---: |
| 800 Hz direct | 422–423 | 327–328 |
| 1,200 Hz direct | 423–424 | 327–328 |
| 800 Hz after EQ | 361–362 | 327–328 |
| 1,200 Hz after EQ | 370–371 | 327–328 |

Halving only the undriven side's pilot scale in an emulated profile
halved its peak to 163–164 counts. Changing only the driven side's
scale left the other peak unchanged. Both outputs matched the original
samples when feedback updates to playback were withheld for the entire
run with the original settings. The pilot therefore cannot confirm
delivery of the records.

The pilot also changes shape with channel activity. In a
[200 ms comparison](build-validation.md#pilot-timing-by-channel), driving
only one input made **both** outputs carry 37.5 ms bursts starting
38 ms apart. Driving both inputs gave a continuous pilot, even with
opposite signal polarities. A monitor expecting a continuous 40 Hz
sine could mistake a normal phase restart for a feedback fault.
The [host monitor replay](build-validation.md#tracking-restarts-in-the-pilot)
confirmed this for every one-sided trial. At the 8 kHz sensor rate,
the 38 ms period is 304 samples. Its strongest components in this
test were at 26.32 and 52.63 Hz. A separate observer using both
components recovered the simulated load classification with accurate
current scaling. The same observer correctly withheld a result for
continuous stereo pilots. Use these findings for offline diagnosis
only. Pilot timing does not identify a safe drive level.

Keep the old quiet-side check confined to the bypass diagnostic.
Using it on this graph would reject every simulated pulse. Simply
ignoring 40 Hz would still leave substantial energy. Before any
speaker trial, verify the post-processing output on both channels
with the speakers disconnected and establish independent limits on
the complete signal. No speaker or profile settings changed.

#### Recognizing program audio behind the pilot

**December 20, factory code in Hexagon emulation.** A constant
40 Hz fit failed to isolate the [two listening samples](#quiet-speech-and-music-on-virx1220)
from the pilot. With a cool synthetic load and the original 96-count
peak, the undriven output reached about 328 counts and also fell
quiet during parts of the DJ excerpt. The [synthetic sine result](build-validation.md#ordinary-playback-and-a-persistent-pilot)
did not transfer. On the 16-bit cold start, 32 of 44 eligible
windows still passed the energy test when replacing voltage,
current or both with the corresponding undriven readings.

The [waveform comparison](build-validation.md#factory-playback-of-the-two-listening-samples)
looks for rapid changes shared by playback and the returned
signal. Under the stronger activity requirement, separate excerpts
provided 656 eligible windows out of 1,440. Comparing the two
inputs identified 1,258 of 1,312 single-input substitutions. The
rest were inconclusive. No healthy window was called a single-input
loss at this setting. A weaker activity requirement did produce a
false alarm.

Both readings could still match audio from 20 ms earlier. Requiring
a better match to current audio removed 30 such matches in this
replay, but a periodic signal can be equally consistent with both.
Use independent transport and timestamp checks. A weak match cannot
authorise playback or establish a fault. This experiment used the
factory algorithms with synthetic sensor returns. It did not verify
the live protection graph, real thermal behavior or speaker limits.

#### Measuring speaker output without a hardware route

**One excursion record during silence can mask a dead link.** In the
[memory-only replay](build-validation.md#memory-only-speaker-output-checks)
we started with 720 ms of silence, then supplied a synthetic 500 Hz
signal large enough to exercise the excursion limiter. These levels
are for emulation only. Both channels and both sample widths gave
the same result to the precision shown.

| When the receiver got records | Final 500 Hz level relative to input |
| --- | ---: |
| Throughout | −7.529 dB |
| Never | −0.094 dB |
| Only the first millisecond of silence | −7.323 dB |
| Only during the 720 ms of silence | −7.404 dB |

In both startup-only cases, invalidating the thermal record left
every output sample unchanged. Invalidating the excursion record
made every sample match the run with no link. The limiter can keep
working from old information. Even a strong reduction in level
cannot establish that fresh measurements reach playback. This
test ran for 500 ms after tone onset and does not establish how
long that state persists.

At the old quiet pulse levels, **all 16 pairs** of connected and
disconnected runs matched at full precision, including both outputs
and the packed sensor monitor. The first output above the old
96-count threshold arrived 8.98–20 ms after pulse onset. A host
that examines a completed 20 ms block could already be too late
to prevent those samples reaching a connected speaker.

The private Linux fixture has separate shared-memory paths for
program audio and sensor data. Selecting by module type alone
returned the program endpoints for both paths. The fixture binds
the exact endpoint instances and checks the serialized graph for
hardware routes. The graph and format checks ran separately from
the Hexagon library replay. Actual DSP routing, conversion, timing
and independent shutdown remain unverified.

#### Checking both feedback paths with zero playback

**December 20, offline.** The playback module produces separate
real-time monitoring reports for temperature control and excursion
control. Both include a resistance estimate for each channel. We
used these fields to check that each control path received a known
change from the voltage and current processor (VI).

With silent program input and the ordinary simulated background
noise, 20 runs with frozen or disconnected data after startup had
exactly the same output and report contents as their healthy controls.
During a tone, a frozen link could leave the temperature estimate
changing every millisecond. Neither a moving value nor a packet
sequence number measures the age of the underlying input.

For a [separate test in memory](build-validation.md#speaker-monitor-packet-tests),
we kept the program input and output at zero. We supplied synthetic
voltage and current directly to VI, then changed the simulated
resistance on one side and then the other. The checker requires both
reports to follow the requested order on both sides. It caught a
frozen thermal record even when the excursion record for the same
speaker kept updating, and vice versa.

This gives us a way to check the routing on a disconnected test
graph if Linux can collect the reports. It cannot establish freshness
once the stimulus ends. A replay of the same successful sequence
could also pass. The installed DSP's ordinary parameter queries do
not provide these packets. The logging path still needs a verified
Linux receiver. No synthetic values should enter a graph driving
physical speakers.

#### Finding the audio DSP diagnostic endpoint

**December 20, diagnostic boot only.** Linux can bring up the
audio DSP's command endpoint without playing audio. The first
QRTR lookup found no servers for service 4097. The installed
firmware waits for a host control announcement on raw instance
64. The [Linux diagnostic router](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/peripheral-qrtr.c#L311-L320)
publishes that instance, looks up command instance 65 and publishes
data instance 66. These are raw numbers, unlike ordinary QMI service
versions and instances.

After Linux briefly advertised only 64, instance 65 appeared on
the node independently identified as the audio DSP. It stayed
advertised after Linux withdrew 64. The [second observation](build-validation.md#audio-dsp-endpoint-discovery)
received no control datagrams. The first capability result is
unknown. An advertised command endpoint cannot tell us which
features the DSP supports or whether it will deliver speaker reports.

**Why a second listener may hear nothing.** In an offline replay,
the firmware's sender skipped repeat offers after its transport
accepted one. A failed send left it free to retry. The initial
three-byte mask included bits for sockets, host framing and diagnostic
IDs under the [router's definitions](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/diag.h#L49-L63).
This is consistent with the quiet repeat. We could not observe the
sender's internal flag on the tablet.

The installed image also has a path to clear the flag without
restarting the DSP. A control-channel hangup queues the host-down
handler, which closes channels and clears the flag. A subsequent
host-up event schedules another offer. This is a static trace.
Withdrawing the Linux listener did not establish that the firmware
saw a hangup. The host-down handler also resets diagnostic state,
so forcing it would affect more than the speaker experiment.

**A dependency during startup.** On virx1220 the registry was empty
before the control announcement. Instance 65 appeared again, but
the listener received no control datagrams. A [replay of the
startup handler](build-validation.md#diagnostic-channel-startup)
showed why a longer wait alone may accomplish little. Connecting
to 64 queued a capability request. The same handler then registered
65 and waited for the data service on 66 before returning to its
event loop. A second request followed a successful connection to
66. The event loop calls the handler synchronously, so the earlier
event can remain pending throughout the wait. The registry alone
cannot distinguish this case from a lost offer.

**Live offer.** The first two-listener check stopped on an unexpected
source. Once the registry cleared, [advertising data before control](build-validation.md#live-audio-dsp-capability-offer)
elicited a 15-byte offer on the same boot. Its mask of `0x0bbef7`
matched the replay. Linux sent no reply, so the agreed framing,
source IDs and delivery of speaker reports remain untested.

Keep the same control socket open throughout discovery. Otherwise
a reply could target a closed port. Do not start the full router
for discovery. Its [feature response](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/diag_cntl.c#L500-L521)
also sends [message filters](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/diag_cntl.c#L413-L424)
and changes operating and buffering modes. Speaker log selection
uses a separate command.
Keep physical playback disconnected when testing report routing.

**A direct packet can arrive too early to prove readiness.**
In a [replay of the firmware's feature handler](build-validation.md#speaker-diagnostic-feature-and-id-replies),
the direct path submitted a record while a source ID was pending.
The buffered path consumed the same kind of input without appending
it. The host must account for outstanding ID requests before
starting a measurement. With the [router's selected features](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/diag_cntl.c#L272-L287),
the test process requested an ID and the resulting buffer had
no source prefix. A separate bit selected that prefix.

#### Which log carries the speaker reports?

The PZ13 calibration database selects **`0x184b`** in the real-time
monitor control for both speaker playback and voltage/current
processing. This holds for both stereo sample widths. The
[public API](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/rtm_logging_api.h#L19-L49)
labels this the voice code and lists `0x19b3` for audio. A receiver
expecting only the audio code would reject the factory selection.
The database describes configuration. It cannot tell us which
subscriptions Windows opens at run time.

The [playback replay](build-validation.md#factory-speaker-report-controls)
found three reports per 100 ms at the factory settings. The
92-byte status record accompanies the thermal and excursion records.
Each of the latter contains ten samples spaced 10 ms apart. The
separate peak history setting is disabled. Enabling the reporting
control without the static tuning flag gave a successful readback
and no reports.

The [disconnected host test](build-validation.md#disconnected-speaker-graph-and-report-timing)
now includes that flag and both intervals in the static playback
profile. The mock transport preserved the profile at both sample
widths. Whether the live DSP accepts it remains open.

The log allocator also checks two bitmaps. In an isolated replay
both had to select the same code. A successful module readback
can coexist with a closed log path. Missing reports alone cannot
diagnose lost voltage or current feedback.

For a disconnected graph test, match the selected code, graph's
actual module instance and report type together. The two speaker
modules share a code, and it can also carry unrelated telemetry.
The [router's log mask](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/masks.c#L319-L337)
replaces the equipment group's selection. Its [readback](https://github.com/linux-msm/diag/blob/23c12c167e93215853af4e59c021551767f6fec8/router/masks.c#L345-L367)
copies the router's own table. It cannot establish what the DSP
had enabled before Linux connected. Do not rely on that table
to restore a shared log group.

The [DSP's own read handler](build-validation.md#reading-back-the-diagnostic-log-selection)
returned the selected group in emulation. Updating the group
also rebuilt a second table whose contents depended on the DSP
state. Restoring the original selection could leave that second
table changed. This rules out using selection readback alone to
prove a reversible test.

The [audio process refresh](build-validation.md#how-the-audio-process-refreshes-the-speaker-log-selection)
read the selection directly in emulation, even when the root
mirror was empty. Its own copies could retain the old speaker
bit after an interrupted refresh that returned success. This
worked in both directions. Logging could remain enabled after
a request to disable it, or remain disabled after a request to
enable it. A subsequent clean refresh recovered in replay.
There is no evidence yet that Linux can verify that refresh on
the running tablet. Keep the shared selection unchanged.

The audio status helper can also report a code enabled while
the allocator rejects it. In a [separate interruption test](build-validation.md#speaker-report-timing-after-an-interruption)
the reporting routine returned success even when the allocator
refused every request. Disabling reporting on the module itself
produced a different result. On re-enable, a thermal report from
the previous window and a newer excursion report could carry the
same packet number. Their internal measurement numbers differed.
For a disconnected test, enable reporting before processing starts
and check both numbers from the first report. Discard a run that
loses alignment. Renumbering packets would hide the evidence.

A 100 ms report interval cannot verify
each 20 ms feedback block or act as a rapid shutdown signal.

The [firmware framing replay](build-validation.md#speaker-report-framing)
also exposed an optional four-byte prefix. Establish the source
ID and framing mode separately before decoding a stream. A partial
datagram, skipped report or duplicate counter invalidates the
measurement. Treat those cases separately from a repeated value
in a complete sequence. A delayed batch alone says little about
when the DSP consumed the estimates.

In the [buffered replay](build-validation.md#buffered-speaker-reports-and-mixed-runs)
the firmware put a single optional source header around several
records. All counters remained valid when reports were substituted
from a different run. Checking which simulated load changed first
caught opposite-order substitutions. Reusing the same order still
allows an old stream to pass.

#### Can the speaker reports hide skipped updates?

**Yes.** In a [disconnected simulation](build-validation.md#disconnected-speaker-graph-and-report-timing)
the producer generated a new pair of estimates every millisecond.
When only one in 20 reached playback, both speakers still responded
to the resistance changes in the right order. The playback module
sent the expected number of reports. The thermal readings kept
changing between updates because the reported values were smoothed.

For this controlled input, requesting one sample per millisecond
and compensating for smoothing exposed repeated estimates. This
located the affected speaker and whether its thermal or excursion
record lagged in 128 simulations. It takes hundreds of milliseconds
of known input to make this comparison. Use it to test the
disconnected graph. A live interlock still needs an independent
way to verify delivery and stop playback promptly.

#### Looking for repeated updates in playback reports

**December 20, offline.** The [pitch test](#where-the-pitch-test-loses-visibility)
could not see a repeated 20 ms sequence between the DSP modules.
The playback processor's detailed reports exposed the repeat even
when every output sample, sensor reading and summary report matched
the control. This test reads resistance estimates separately for
each speaker's thermal and excursion controls.

In a [timing sweep](build-validation.md#repeated-estimates-in-playback-reports)
the factory excursion reports exposed 24 of 192 repeated intervals.
At one sample per millisecond, the checker located all 192 excursion
and 192 thermal repeats. With playback held at zero and varying
synthetic sensor input, it also located 512 of 512 repeats across
48 runs. Every audio output sample stayed zero. The shorter
interval was tested offline only. No tablet settings changed.

The thermal report smooths its input. To look for the repeated
input, the checker estimates it from two consecutive outputs.
It also checks for duplication of the reported values themselves.
Copying already smoothed values can break the reconstruction at
the first sample of the copy. Keep the two tests separate. A
match alone does not locate the fault.

A genuinely periodic 20 ms input also matched. Use a known varying
sequence in a disconnected experiment. Constant input gives no
evidence either way. A report arriving after a repeat can help
diagnose it, but cannot prevent the affected samples from playing.
These results leave physical protection and real report delivery
unverified.

#### Can a quiet test confirm that playback received estimates?

**At startup, partially.** In a [private emulation](build-validation.md#quiet-checks-of-the-playback-model),
lowering one thermal target from 90 to 40 °C made the output
level sensitive to a missing first estimate. With a cool
estimate on that side the output settled near the input level.
Clearing just that side's validity bit from startup reduced both
outputs by 12 dB. Clearing the other side's bit did not. Exchanging
the selected target exchanged the result. Withholding validity for
only the first second produced attenuation followed by recovery.

This can identify which estimate a model consumes in a controlled
test. A genuinely hot device could also attenuate. Freezing the link
after a cool first second did not trigger the same response. The
modified profile is unsuitable as a live fault detector.

The [playback peak log](build-validation.md#reading-peak-logs-through-the-playback-module)
provided a separate clue about excursion data. In the simulated
startup with no control link the peak travel estimates were lower
than in the connected run. Connecting after one second changed both
reported peaks at the next query. Disconnecting after one second
left them unchanged for the remaining three seconds. Supplying all
zero sensor samples still produced peaks close to the connected run.
These values describe the model. They cannot verify actual cone travel
or certify continuing delivery. The ASUS profiles disable this log.

In a [disconnected simulation](build-validation.md#checking-the-speaker-paths-with-module-queries),
varying the modeled load on alternating sides and stepping up the
program level let us check both paths through the playback module
without changing the shared diagnostic log selection. All 12 driven
controls passed and the check rejected 72 injected faults. But the
peaks also passed when playback received only one update in 20.
Detecting gaps requires an independent measure of delivery timing.
The simulated inputs are unsuitable for a live speaker test.

The [processed waveform test](build-validation.md#checking-estimate-delivery-through-processed-audio)
could distinguish sustained intermittent delivery from the tested
fixed delays without DSP logging. The two challenges separately
exercised the excursion and thermal controls. The thermal test
needed 470 ms to show the first difference. A single 80 ms hold
at 1,940 ms produced no difference at all in the 4.5-second run,
even though all 80 thermal records changed at the producer. Use
these comparisons for disconnected diagnostics only.

For Linux, keep three questions separate. Is each raw input arriving?
Is playback still receiving both estimates? Does output actually fall
when either path fails? The first cannot answer the other two. A
host read of a peak alone must never release a playback interlock.

#### Heat prediction with a frozen temperature

**December 22, offline Hexagon tests.** The playback library can
reduce gain even after temperature updates stop. It can also leave
gain unchanged with fresh updates. Linux needs an independent check
that sensor data is arriving. A volume change cannot establish that.

Extended the [quiet replay](#emulated-playback-with-stale-temperature-readings)
with a step in signal level. The ASUS dynamic record selects
[thermal method 2](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L960-L967)
(feedforward). The reported temperature stayed below the 90 °C
target. In the first comparison both 1 kHz tones stepped from
1,000 to 28,000 counts at 500 ms and returned at 4,500 ms. With the
left reading fixed at 85 °C and the right at 25 °C, both outputs
first differed from the 25 °C reference in the frame starting at
505 ms. Both were down 5.17 dB at 1 s and 3.17 dB at 4.5 s. The
difference was below 0.01 dB by 4.7 s. Withholding all temperature
updates from 500 ms onward produced identical samples to repeating
the last values for the remaining 6.5 s, for both warm and cool starts.

When only one tone stepped up, putting the 85 °C reading on the
louder channel reduced both outputs by 5.17 dB for left drive and
4.99 dB for right drive at 1 s. Putting it on the quiet channel
changed levels by less than 0.01 dB. Switching to method 1 removed
the extra reduction in the two-tone left-warm case. In separate
24-bit runs, zeroing the left thermal resistance field (dynamic
word 75) reproduced the cool output exactly. Zeroing only the right
field (85) preserved the warm output. Halving both from 2,387 to
1,193 reduced the difference to 3.00 dB. This is consistent with
per-channel heat prediction followed by linked stereo gain.

Repeated the one-sided step at 2 kHz with supply and excursion
processing active. Each row compares 85 °C on the louder channel
with 25 °C on both, at the same simulated supply and drive. The
quiet side stayed at 1,000 counts. Columns give the fundamental
on the driven side in separate left and right runs at 1 s.

| Supply | Step peak | Cool output, L / R counts | Warm change, L / R |
| --- | ---: | ---: | ---: |
| 4 V | 28,000 | 18,285 / 19,463 | −2.58 / −2.78 dB |
| 4 V | 4,375 | 4,331 / 4,331 | 0 / 0 dB |
| 3 V | 28,000 | 10,298 / 10,510 | 0 / 0 dB |

At 4 V and 28,000 counts, withholding the warm updates again matched
repeating them sample for sample. As a positive control, stepping
the driven channel to 100 °C reduced both outputs by 11.95–12.01 dB
by 2.5 s in every row. The [replay](build-validation.md#december-22-2026-thermal-replay)
used synthetic inputs. The high levels are emulator stimuli only.
They establish neither physical coil temperature nor a safe drive level.

#### Playback history in the thermal controller

**December 22, offline.** Two passages can have the same signal,
temperature input and starting volume and receive different attenuation.
The [history replay](build-validation.md#thermal-history-replay) used
the factory playback library. No speaker was driven.

Held the first temperature input at 85 °C and the other at 25 °C.
After a 500 ms quiet interval, the first channel stepped to a 1 kHz
sine at 28,000 counts peak. Its level in the last 100 ms of the gap
matched the quiet control within 0.001 dB. Measured the fundamental
in the final 10 ms of the first half second of the loud passage.
The reference used 25 °C throughout. The second channel stayed
quiet except in the opposite-channel test.

| Earlier loud passage | Change at 500 ms |
| --- | ---: |
| None | −5.115 dB |
| 100 ms | −4.948 dB |
| 400 ms | −4.629 dB |
| 1,200 ms | −4.158 dB |
| 2,000 ms | −3.762 dB |
| 1,200 ms on the opposite channel | −5.115 dB |

With a 1,200 ms lead-in, extending the gap to 1,500 ms still gave
−4.280 dB. Moving the lead-in alone to 5, 11 or 19 kHz permuted
the same 48 samples each millisecond. The subsequent 1 kHz output
remained within 0.001 dB of the 1 kHz lead-in in all 250 windows.
Switching to thermal method 1 or zeroing the first thermal resistance
removed the history effect in the separate 100 ms gap control.

With supply and excursion processing active, used 2 kHz, simulated
4 V supply, 1,200 ms lead-in on the driven channel and 500 ms gap.
Started at 85 °C on that channel and changed its reading at the start
of the probe. Each result compares with its own cool control.

| Reading during probe | First channel, quiet / loud lead-in | Second channel, quiet / loud lead-in |
| --- | ---: | ---: |
| 85 °C | −2.52 / −1.43 dB | −2.72 / −1.65 dB |
| 90 °C | −4.71 / −3.24 dB | −4.88 / −3.44 dB |
| 100 °C | −11.12 / −9.97 dB | −11.21 / −10.08 dB |

At 100 °C all four reached about −12 dB by one second. At 85 °C,
omitting thermal messages for the entire 2.5 s probe produced the
same samples as sending unchanged readings every millisecond.
The gain history cannot signal that the sensor is alive.

These results support separate power histories before linked gain.
Restoring just one part of the modeled history produced errors of
up to 10.67 dB in a replay. A driver that loses the continuity of a
sensor or stream cannot assume an idle interval cleared this state.
The [offline calculation](../scripts/speaker_thermal.py) reconstructs
modeled power and the thermal gain request. It gives no safe restart
interval, physical power rating or temperature estimate.

#### Which samples reach the thermal detector?

**December 22, offline.** In the emulated factory playback path the
thermal detector used the **first 24 of 48 samples** from each
millisecond. Playback retained the full block. The distinction matters
for signals synchronized with those boundaries. We have no live trace
of the Windows graph.

The inner function at `0xb03dd848` checks for 48 frames and forms a
16-bit copy of both output channels. The call at `0xb03ddc38` passes
48 to the history routine at `0xb03df2b8`. That routine uses a bounded
byte copy at `0xb0035038`. Both the request and the per-channel limit
were 48. The destination holds 96 bytes. Its remaining half stayed
zero from initialization in ordinary replay. Seeding that half in
the emulator showed that it kept its previous contents. The
[copy and signal tests](build-validation.md#thermal-detector-input-and-alignment)
covered the two-channel 16-bit and 24-bit profiles.

**Effect on gain.** Repeated half a millisecond of a gated sine and
half a millisecond of zeros, then swapped the two halves in separate
runs. With the supply and excursion paths active, the two alignments
matched within 0.001 dB RMS on the cool control. With a synthetic
85 °C reading on the driven channel the processor reduced the level
by different amounts. Each entry compares the output with its
own 25 °C control, 400–500 ms into the passage.

| Input | First record, dB | Second record, dB |
| --- | ---: | ---: |
| 5 kHz first half | −1.20 | −1.38 |
| 5 kHz second half | 0.00 | 0.00 |
| 9 kHz first half | −1.99 | −2.19 |
| 9 kHz second half | 0.00 | 0.00 |

The [PCM replay](../scripts/speaker_thermal.py) compares the observed
selection with integrating all 48 samples. Across the earlier speech
and DJ excerpts at all alignments, the two histories differed by at
most 0.141 and 0.050 dB respectively after the first 500 ms. Those
figures compare estimated powers. They do not measure audible gain.
The installed speaker chain has no thermal estimator. Keep the
half-block convention confined to factory comparisons. A prospective
controller needs every sample and independent validation of the
conversion to actual heat.

#### Thermal gain and stereo linking

**December 22, offline.** Both speaker records use the same thermal
controller coefficients after their individual power conversions.
Each millisecond, each side compares the conditioned temperature with
90 °C. The processor adds back a heating estimate from 121 ms earlier,
filters the result and subtracts the current estimate. That makes a
recent increase in power count against the remaining temperature
margin before the sensor catches up.

The controller responds to the margin, its accumulated history and
its change since the previous millisecond. The derivative term can
move gain quickly. In a synthetic step with temperature held at 85 °C,
the first request hit −12 dB and the next was −5.72 dB. The step
was injected inside the model, bypassing normal power smoothing.
That run used the isolated library's derivative coefficient of 800.
With [the ASUS coefficient of 700](build-validation.md#speaker-protection-through-the-module-interface)
the second request was −5.80 dB. The difference changes with the
rate of heating, so a fixed offset cannot correct it.
Each side keeps its own history. The more attenuated request applies
to both speakers. The −12 to 0 dB range describes this stage alone.

The [offline replay](build-validation.md#thermal-gain-replay) now
defaults to the ASUS setting. It matches both channel requests given
the emulator's smoothed power and conditioned temperature. In the
full module replay both temperatures first updated 13 ms after the
start of the test signal, even with just one channel driven.
Do not start the model's validity counter at the first VI message.
This does not identify the installed assemblies, prove a physical
temperature reading or supply a fallback for stale measurements.
The installed PipeWire plugin has no sensor inputs. It handles sample
peaks separately from this calculation.

#### Losing feedback while gain is reduced

**December 22, offline.** Losing the voltage reading on the hotter
simulated speaker **increased both outputs**. The earlier
[cool-input tests](#from-voltage-and-current-faults-to-playback) started
with no thermal reduction to lose. Neither test includes the Windows
host's response to faults or a physical speaker.

The [paired library tests](build-validation.md#thermal-feedback-loss-and-recovery)
fed the VI library's estimates into playback. Supply and excursion
processing stayed active. Removed the indicated input for 800 ms,
then restored it for 800 ms. Each entry compares the 1 kHz output in
the last 100 ms of each interval with the same interval in a healthy
control replay. Positive numbers mean louder. Both output
channels agreed. The columns identify which input pair ran hot.

| Input removed | First pair, during / after (dB) | Second pair, during / after (dB) |
| --- | ---: | ---: |
| Voltage | +6.15 / +8.70 | +6.27 / +11.96 |
| Current | −4.98 / −3.30 | −2.32 / −0.04 |
| Both | −0.02 / −0.01 | −0.02 / 0.00 |

**Why recovery matters.** With voltage missing, the VI calculation
reported falling temperature before clearing validity at 84–85 ms.
The playback controller held its last estimate while invalid.
Every invalid millisecond increased the allowed change on the next
valid tick by about 0.064 °C. The first readings marked valid after
restoring voltage were −107 and −119 °C. The accumulated allowance let
the conditioned estimates fall by over 50 °C in one tick. Even at
the end of the run they were about 12 °C below the incoming readings.
These numbers describe estimator failure. No speaker cooled that way.

**A missing write behaves differently.** With one channel reporting
93 °C, sent one 89 °C update, then skipped the setter for 800 ms.
Output matched continuous 89 °C updates sample for sample. Both tones
were 5.39 dB louder than the constant 93 °C control at the end of the
gap. Explicit invalid updates after the same step produced only a
0.09 dB change. The retained valid target kept driving the controller
even as the underlying message aged.

The [Linux diagnostic](../userspace/README.md#passive-feedback-monitor)
can reject loss of the raw signal. It cannot certify the freshness
of the downstream estimate. A protection path needs to check the
age of the input used for each estimate and retain the fault across
reconnection. A returning validity flag alone cannot justify release.

#### Emulated playback with stale temperature readings

**December 19, offline.** After a cool reading, stopping temperature
updates for ten seconds produced exactly the same stereo samples as
continuing to supply that reading. Raising the simulated temperature
on either side reduced the 1 kHz tone on **both** outputs by about
12 dB. The last temperature mattered. The absence of new readings
alone triggered no additional attenuation in these tests.

Ran the installed-image playback library under QEMU Hexagon 8.2.2
with a freestanding Clang/LLD 18 harness. Each case started in a new
process. The harness used the library's own initialization, allocation
size queries and setters, with the ASUS stereo static and dynamic
records (`0x080011e8` and `0x08001532`). Both formats selected linked
gain, method 2 and a 12 dB maximum thermal cut. Checked return codes
from the inner processing function at `0xb03dd848` on every frame.

Each run supplied 11,000 frames of 48 samples per channel at 48 kHz.
Both inputs carried a 1 kHz sine with a peak of 1,000 signed 16-bit
counts, scaled by 4,096 for the 24-bit path. For the first second
both thermal records carried a valid 25 °C in Q22. Then the harness
varied the records sent through library setter `0x12345699`. All
temperatures were synthetic. No physical speaker was driven.

| Following ten seconds | Result in both formats |
| --- | --- |
| Repeat 25 °C every frame | Reference output. The tone level stayed within 0.01 dB of the initial level at the end. |
| Stop calling the thermal setter | Both outputs matched every sample of the reference. |
| Clear the validity word and send 190 °C | Both outputs matched every sample of the reference. |
| Alternate valid 24.75 and 25.25 °C | Both outputs matched every sample of the reference. |
| Step both to a valid 190 °C | Both tones fell by 12 dB. |
| Ramp just one side from 25 to 190 °C over 3.3 seconds, testing each side separately | Both tones fell by 12 dB in each run. |
| Ramp both, then stop updates at 4.5 seconds elapsed | Both tones remained down 12 dB at the end. |
| Ramp both, then resume 25 °C at 4.5 seconds elapsed | Both tones returned to their initial levels by the final window. |

Compared all output samples for equality within each format. Measured
the 1 kHz component by sine and cosine projection over 100 ms windows,
relative to the last 100 ms before the change. The final hot readings
gave −12.004 dB at 16 bits and −12.003 dB at 24 bits. Other waveform
components affect peak and broadband RMS readings.

These 18 runs isolate the thermal input to the playback library.
They omit the VI producer, shared transport, live excursion updates,
CPS, host fault handling and amplifiers. They cannot establish what
the complete Windows graph does, a safe timeout or a safe output
level.

**Missing temperature at startup and on one side.** A further 11
fresh processes per format used the same profiles, tone and 11 s
duration. Each one-sided condition was run separately for left and
right. All temperatures were synthetic.

| Thermal input to the emulated playback library | Both outputs, 16 and 24 bits |
| --- | --- |
| Never call the thermal setter | Every sample matched the continuous 25 °C reference. |
| Mark 190 °C invalid from startup on both sides, or on one side with the other valid at 25 °C | Every sample matched the reference. |
| Keep one side invalid and step the valid side from 25 to 190 °C at 1 s | Both outputs fell by 12 dB. |
| Step one side to 190 °C at 1 s, then send invalid 25 °C on that side at 4.5 s while the other stayed valid and cool | Both outputs were still down 12 dB at 11 s. |
| Same transition with a valid 25 °C at 4.5 s | Both outputs returned to the reference level by 11 s. |

The 100 ms windows ending at 4.5 and 11 s showed −12.004 dB at
16 bits and −12.003 dB at 24 bits when attenuated. A missing first
reading produced no observed gain reduction. A valid hot reading
on one side could still reduce both outputs. Linked gain alone
therefore cannot establish that both sensors are reporting.
The [Linux diagnostic](#silent-tests-with-both-streams-open) checks
raw feedback delivery separately. It cannot detect a stale temperature
estimate downstream of a healthy feedback stream.

#### Playback telemetry and output after silence

**December 19, private Hexagon emulation.** Playback can report a
valid temperature packet every 100 ms even when it has never received
a temperature update. Neither of the following interfaces establishes
that VI is supplying fresh estimates for both speakers.

**Peak logging.** The installed playback getter dispatches
`0x080011f2` to `0xb03e71c0`. It checks that the library is active
and logging enabled before calling the library with `0x12345698`.
Both ASUS stereo static records have logging disabled. The newer
[public logging ID](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L1615-L1676)
falls outside this firmware's getter table.

In a copy of the static record, enabled peak logging and read the
36-byte stereo result twice every 250 ms. All 24 replies per run
matched across three conditions with identical audio. These were
continuous 25 °C, no thermal setter calls and 25 °C until 500 ms
followed by no calls. A synthetic 190 °C step on either side changed
the corresponding peak field. The cool stereo output matched the
original profile sample for sample with logging on or off.

**Thermal telemetry.** In a separate run with peak logging off, set
the thermal demo downsampling ratio to 10 and smoothing to 512 in
Q16. Polled the internal getter `0x12345681` after each 1 ms frame.
The playback wrapper uses this for real-time monitoring. Ordinary
GET requests for `0x080011ef` through `0x080011f1` go to the unsupported
handler. No Linux access to these packets was demonstrated.

Each of 12 cases per format produced 30 valid 264-byte records
with counters 0 through 29. Compared every byte and delivery time.

| Simulated temperature input | Identical telemetry |
| --- | --- |
| No updates from startup | Valid 50 °C throughout, or both sides invalid with a nominal value of 190 °C |
| Stop updating at 500 ms after valid 25 °C | Continue sending 25 °C |
| Mark one side invalid at 500 ms and increase the other by 1 °C every 250 ms | Keep the first side valid at 25 °C and apply the same increase to the other side. Both channel orders matched. |

A valid step to 190 °C on either side appeared in the corresponding
temperature field. The 50 °C value cannot identify missing feedback.
The packet counter tracks playback processing in this experiment.

**Input silence.** The peak experiment ran nine cases per format
using Clang/LLD 18 and QEMU Hexagon. The silence control stayed at
zero for three seconds. Other runs supplied 250 ms of zeros, two
seconds of the preceding 1 kHz tone and 750 ms of zeros. For stereo
drive, the 40 Hz component matched the configured pilot frequency.
Over 2.0–2.1 s it remained near 328 counts while the hot step reduced
the 1 kHz component from about 990 to 249 counts. Values use the
16-bit input scale, dividing the wider samples by 4,096.

After the input returned to zero, the last stereo output sample with
magnitude at least one count occurred about 37 ms later in both
formats. After 100 ms the 16-bit output was zero. The wider path
retained a constant offset below one count through the end. This was
continuous processing of zeros. The [watchdog tests](#silent-tests-with-both-streams-open)
used a different graph and issued a stop command. These times cannot
be added to estimate electrical cutoff. Check the pilot and residual
output independently when measuring attenuation under load.

#### From voltage and current faults to playback

For the [repeat with a hot input](#losing-feedback-while-gain-is-reduced),
the result depended on which lane failed.

**December 19, offline Hexagon emulation.** The factory VI library
detected a zeroed voltage or current input. Playback still produced
the same samples as the healthy control throughout the three-second
fault. This tests the two libraries together. A host or amplifier
could respond separately in a complete Windows system.

Used the ASUS two-speaker static, thermal, excursion and maximum
temperature records. Selected normal mode with synthetic resistance
references of 7 and 8 Ω at 25 °C. Supplied 8 samples per lane per
millisecond at 8 kHz. Voltage was the sum of 40 and 800 Hz sines
with peaks of 300 and 100 counts. For a repeatable resistive load
model the current inputs scaled those samples by 6/7 and 649/800
respectively, rounding toward zero. These are test signals, with no
physical load or per-device calibration involved.

The first 25 runs isolated VI. A further 22 passed its thermal and
excursion records directly to the 16-bit playback library every
millisecond. Each run used the same 1 kHz stereo playback input.
The stimulus changed at 1 s, returned to normal at 4 s and ended
at 5 s. The synthetic VI input was independent of playback output.
The test omitted acoustic coupling, Windows host policy, CPS and
the physical amplifiers.

| Change to one lane | VI result | Stereo playback |
| --- | --- | --- |
| Zero voltage | Code 1 and invalid thermal data at 78 ms on either side | Matched the reference throughout the five seconds. |
| Zero current | Code 2 and invalid thermal data at 76 ms on the left and 75 ms on the right | First difference 90 and 91 ms respectively **after restoration**. Both tones were down 12.004 dB in the last 100 ms. |
| Replace voltage or current with varying values from −4 to 3 counts | Same codes and initial delays as zeroing the corresponding lane | The final 100 ms of the fault matched the reference tone level within 0.01 dB. |
| Loop the last 120 ms of voltage or current on either side | Code 0 and valid thermal data for all 3,000 affected frames in each case | Every output sample matched the control. |
| Zero both inputs on either side, or all four inputs | Code 2 appeared after 164–165 ms | Every output sample matched the control. |

**Notification path.** Tested the firmware VI process function at
`0xb03ea50c` with a simulated client registration, callback and
shared buffers. Stubbed the framework logger in the emulated copy.
Checked both buffer counters and record sizes, then supplied each
new pair of records to playback. The static VI field at byte 36
maps to internal offset `0x50`. With the ASUS value zero the wrapper
skipped diagnostic polling and sent no `0x08001538` callback during
the four individual zero-input faults. Direct use of the internal
diagnostic getter in the earlier tests bypassed that gate.

With only this field changed to one, the healthy control reported
`(2, 2)` at startup before the first valid thermal estimates at
34 ms. Each later individual zero-input fault generated two callbacks
one frame apart, with the affected side in the correct position.
There was no separate recovery notification. Enabling the field
changed some excursion records during the current-loss trials. The
thermal records and audio matched the corresponding disabled runs.
These callbacks were observed inside the emulator. Delivery to a
Linux or Windows host remains unverified.

The wrapper ran 16 cases with four separate sample arrays and 17
with two packed inputs. Every unpacked halfword matched the supplied
lane in the packed tests, including the single-lane replays. With
diagnostics enabled, zeroing all four lanes first reported `(0, 2)`,
then `(2, 2)` one millisecond later. A parser that stops on the first
zero can miss an isolated fault on the second speaker. Inspect both
entries independently and keep the first fault latched.

The Linux monitor needs independent checks for repeats and missing
updates. Variation alone can pass a noise-only lane. A diagnostic
event alone cannot prove that playback stopped or safely restarted.

#### Factory thermal and excursion controls in emulation

**December 19, offline Hexagon tests.** A 500 Hz input produced
**7.38 dB more output** when the playback library never received
excursion records than when it received one per millisecond. Once
initialized, it continued limiting during a three-second gap. Even
zeroed sensor inputs could yield a working limiter. Neither an output
level check nor a successful setter proves feedback health.

Used the installed-image libraries and ASUS stereo profiles in both
sample formats. Each [test process](build-validation.md#december-19-2026-speaker-model-tests)
started fresh. All changes below were to private copies in the emulator.
No speaker was driven. The public [thermal](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L741-L794)
and [excursion](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L832-L876)
definitions suggested the field meanings. Changing one field at a time
tested them in the PZ13 version. Word indices start at zero in the
988-byte dynamic payload `0x08001532`.

| Control | First / second speaker words | ASUS values | Evidence |
| --- | --- | --- | --- |
| Thermal target, Q6 | 78 / 88 | 90 / 90 °C | Reducing either to 70 °C made an 80 °C input on that side cut both outputs by 12 dB. Changing the opposite target had no effect at 80 °C. |
| Modeled travel limit, Q27 | 94 / 172 | 0.42 / 0.45 mm | Halving just the first or second limit produced a corresponding 0.210 or 0.225 mm logged peak at 4,000 input counts. Both outputs fell by 2.69 or 1.11 dB relative to input. |
| Amplitude limit, Q27 | 95 / 173 | 0.901 / 0.901 | Without excursion updates, halving either limit reduced the 500 Hz fundamental by 6.02 dB relative to the unchanged profile at 30,000 counts. |

**Temperature.** With a 1 kHz tone at 1,000 counts, held both synthetic
readings at 25 °C for 500 ms and raised one side in 2.5 s steps. At
the factory targets, 80 then 100 °C gave 0 then −12.00 dB relative to
the cool baseline. A separate 89, 91, 93 °C sequence gave 0, −2.14 and
−8.02 dB on both sides. These are the last 100 ms of each step. The
90 °C setting is a controller target. It establishes neither the coil's
maximum safe temperature nor the accuracy of a live estimate.

**Excursion.** Used the [synthetic 7 and 8 Ω references and four VI
signals](#from-voltage-and-current-faults-to-playback) independently of
the playback tone. Held thermal input at 25 °C, enabled peak logging
and sampled the 36-byte stereo result every 250 ms. Supplied the
76-byte excursion record via `0x1234569a`. Both outputs tracked each
other in the last 100 ms of each one-second step. Levels are relative
to input on the 16-bit scale, with wider samples scaled by 4,096.

| 500 Hz input peak | No excursion record from startup | Record every millisecond |
| ---: | ---: | ---: |
| 1,000 | −0.10 dB | −0.10 dB |
| 4,000 | −0.10 dB | −0.10 dB |
| 8,000 | −0.09 dB | −1.45 dB |
| 16,000 | −0.09 dB | −7.47 dB |
| 24,000 | −0.09 dB | −10.99 dB |
| 30,000 | −0.22 dB | −12.11 dB |

Without the record, halving either travel limit left all six seconds
of stereo output identical to the unchanged profile. With updates,
the first modeled peak reached 0.42 mm at 8,000 counts. At 30,000
counts with the **modified** first limit of 0.21 mm, the reported
peak reached 0.376 mm and the exceedance counter reached two. A
configured travel target does not guarantee a hard ceiling.

**Missing and stale data.** After one second each at 1,000 and 4,000
counts, held 16,000 for four seconds. Withholding the setter or
replaying the last record for the first three seconds of that hold
gave −7.47 dB in the sampled windows. Samples differed from continuous
updates starting at the level change. Delaying the first call until
three seconds after startup left output identical to the no-record
case up to that call, then limiting appeared.

In separate startup trials, zeroed both raw inputs of one or both
speakers while continuing to forward the resulting excursion records.
Each affected side reported diagnostic code 2 at the end. With both
sides zeroed, output still measured −7.32 dB at 16,000 counts. With
only the second pair zeroed the entire stereo output matched the
healthy control. Check each raw pair, estimator fault and delivery
path independently before relying on the model. An instrumented
load is still needed to relate these digital gains to terminal power,
temperature and actual cone travel.

#### Travel reserved by the factory limiter

**December 21, offline.** The PZ13 stereo profile reserves about
12% of each speaker's modeled travel before limiting program audio.
The DSP subtracts a pilot allowance and a fixed DC margin from the
travel target. It adds them back when reporting the peak. This
explains why its peak log can show motion even with silent input.

| Stereo record in DSP order | Pilot allowance | DC margin | Travel target | Remaining modeled travel |
| --- | ---: | ---: | ---: | ---: |
| First, words 92–94 | 0.007071 mm | 0.042 mm | 0.420 mm | **0.370929 mm** |
| Second, words 170–172 | 0.007071 mm | 0.045 mm | 0.450 mm | **0.397929 mm** |

The [AudioReach field definitions](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L838-L876)
suggested the units. The [per-channel replay](build-validation.md#per-channel-travel-margins)
tested the actual calculation in the tablet firmware. With either
input driven alone, removing both margins increased its fundamental
by 1.08 dB on the first channel or 1.07 dB on the second at both
200 and 500 Hz. Substituting the remaining travel for the target
and zeroing the margins reproduced every PCM sample when computed
in the DSP's floating-point order. The logged travel changed.

The four-channel records share the 0.901 amplitude threshold but
use 0.45 / 0.60 / 0.45 / 0.60 mm targets and a 0.010 mm pilot
allowance. Linux's four PCM slots alone cannot identify a matching
Windows calibration. These are model parameters in DSP order.
Neither physical cone displacement nor the Windows runtime route
was measured.

#### When the bass gain floor wins

**December 21, offline.** The factory bass controller can report
travel above its own targets. In a [500 Hz stress replay](build-validation.md#bass-gain-floor-and-travel-reports)
the playback DSP computed a low-band gain below 0.16 but applied
**0.25059**. This minimum is word 65 in the stereo dynamic record,
about −12 dB. The separate amplitude gain stayed at unity during
the steady test. The thermal input was 25 °C and both simulated
supplies were 4 V.

| Full-scale stereo stimulus in emulation | First reported peak | Second reported peak |
| --- | ---: | ---: |
| Profile travel targets | 0.420 mm | 0.450 mm |
| Factory minimum gain | 0.49814 mm | 0.46053 mm |
| Half the minimum gain | 0.42000 mm | 0.39629 mm |
| Minimum set to zero | 0.42000 mm | 0.39629 mm |

The last two trials produced identical PCM. Changing only the floor
was sufficient to explain the excess in this test. On the factory
setting the modeled excess continued during a 4.95-second tone.
The peak report also lagged the first excess and retained an earlier
maximum after the tone ended.

For Linux, keep the unconstrained travel request visible before
applying any gain floor. A readback of the configured travel targets
cannot establish that the processor stayed within them. This test
used synthetic feedback independent of the tone. It says nothing
about actual cone motion, the active Windows graph or the level
that upstream processing would deliver. No live speaker was driven.

#### Reported and modeled speaker travel

The factory library exposes several different peaks. Channel field
`0x58` reflects the bass calculation. Using it to reconstruct final
travel missed up to 0.01605 mm in the [3 V replay](build-validation.md#factory-gain-on-speech-and-music).
The final stage uses the peak at `0x6c` after both gains, multiplied
by the scale at `0x3cc`, plus the pilot and DC margins at `0x3d4`
and `0x3d8`. Offsets refer to the inspected playback build.

Reading every 250 ms and taking the largest value in just that
interval disagreed with the reported peak in 942 of 1,000 channel
comparisons at 0.000002 mm tolerance. The following rule fit all
1,000 to within 0.000000032 mm while the overrun counters stayed
zero. Retain the largest modeled peak since reset. When the current
peak is within target, report the smaller of that maximum and the
target. While above target, hold the previous report. The
[duration sweep](build-validation.md#short-peaks-missing-from-travel-reports)
showed a different result after the counters advanced. A 980 ms
burst left no above-target report even during the burst.

For offline comparisons, use [`speaker_travel.py`](../scripts/speaker_travel.py).
For each channel and millisecond, call `motion_coefficients` with
the current four Q24 words and the three
[profile fields](#predicting-both-gains-from-feedback). Holding
the last three feedback words fixed caused errors of up to
[0.05749 mm](build-validation.md#checking-the-factory-motion-estimate).
Call `motion_peaks(blocks)` separately per channel from reset.
For each millisecond supply 24 samples of the
low band at 24 kHz, the current filter coefficients in
`(b0, b1, b2, a1, a2)` order and both linear gains. The filter
carries its state across blocks and applies the windowed gain to
the preceding block. Feed silence to include the tail. Apply the
per-channel scale and margins to each result before comparing with
the target. This checks the supplied model and gains only. It cannot
measure physical excursion or establish a safe playback level.

#### Checking a modeled travel request offline

The [offline checker](../scripts/speaker_travel.py) tests whether a
single gain could satisfy both speakers for one millisecond. Supply
each side's remaining travel and 24 pairs of modeled motion estimates
in matching units. For each pair `(x, y)`, the predicted motion at
low-band gain `g` is `x + g × y`. These are internal motion estimates,
not PCM samples, current readings or microphone data.

This synthetic example runs from the repository root with Python 3.

```python
from scripts.speaker_travel import gain_interval

first = (2, [(0, 0)] * 23 + [(1, 8)])
second = (1, [(0, 2)] * 24)
interval = gain_interval(first, second)
assert interval is not None
low, high = interval
assert high == 1/8
assert not low <= 1/4 <= high
```

Here the last pair on the first speaker caps the shared gain at 1/8.
The example floor of 1/4 violates that constraint. Opposite signs
can also require a **minimum** gain for cancellation. The checker
returns `None` when the constraints have no common solution and
rejects invalid budgets or incomplete blocks. It uses rational
arithmetic offline. `gain_interval` assumes the caller has already
accounted for filter state and prior requests in the motion estimates.

#### Factory amplitude and power limits

**December 21, offline.** The PZ13 Windows calibration database sets
the amplitude threshold to **0.901 of digital full scale** on both
speakers (−0.906 dBFS). It also stores **8 W** per channel and a
**3.5 W** hot endpoint. The separate power limiter is **off** in the
default and both tagged stereo profiles. The amplitude, thermal and
excursion controls still operate in those profiles. Do not treat 8 W
as a continuous speaker rating or a Linux output target.

For SP instance `0x411a`, the 988-byte dynamic parameter `0x08001532`
matched byte for byte across all three selections. The public AudioReach
[channel fields](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L838-L876)
and [power modes](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L1152-L1175)
use a different revision. The offsets below come from the PZ13 binary
and [differential replay](build-validation.md#factory-limiter-replay).
Indices count 32-bit words from zero, excluding the parameter header.

| Field | Words | First / second channel |
| --- | --- | --- |
| Power mode | 66 | 0, shared |
| Modeled peak voltage at digital full scale | 74 / 84 in Q10 and 91 / 169 in Q24 | 13.7402 / 13.8711 V |
| Amplitude threshold | 95 / 173 in Q27 | 0.901 / 0.901 |
| Power threshold when enabled | 96 / 174 in Q27 | 8 / 8 W |

The two voltage representations agree exactly after shifting the Q10
integers left 14 bits. The independent VI parameter `0x08001384` gives
13.740 and 13.871 V at words 30 and 160 in Q24. Multiplying by 0.901
gives **12.38 / 12.50 V peak in the model**. These are scaling
calculations. [Quiet Linux playback](#checking-the-factory-gain-model-against-linux)
tests the predicted feedback ratio. Actual output voltage and Windows
playback gain remain unmeasured. The pilot
and transient response can also take individual samples above the
nominal amplitude threshold.

At 2 kHz, with identical full-scale sines and cool synthetic feedback,
halving either amplitude setting halved the fundamental on both channels.
Doubling both modeled Q24 voltage scales left the output unchanged.
Changing both power thresholds from 8 to 0.5 W also left every sample
unchanged. Forcing mode 1 in the emulator made the same voltage and
power controls effective. Each halving of the power setting reduced
the fundamental by about 3 dB.

The separate [mode 2 record](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L1841-L1888)
is `0x0800135a` on this DSP. It specifies 500 ms attack, 20 s release,
a 90 °C target, a 20 °C transition range and 3.5 W per side at the
hot end. **The temperature source matters.** With mode 2 forced, the
power reduction followed the temperature field in the excursion
message. Changing only the separate thermal message exercised thermal
attenuation but gave the same output in modes 1 and 2. A successful
temperature update on one path cannot establish freshness on the other.

The installed Windows calibration manager builds a separate operating
mode request (`0x080011e9`). That selector is distinct from dynamic
word 66. No direct override of the two limiter parameters was found
in the checked Windows drivers. A table lookup, a later command or
another component could still change the settings. Windows playback
was not traced. Existing Linux gain, EQ and protection settings stay
unchanged.

#### Amplitude threshold, stereo balance and recovery

**December 21, offline.** In [30 additional DSP runs](build-validation.md#amplitude-and-recovery-tests)
the factory threshold controlled gain. Individual samples could exceed
it. A 1 kHz burst reached **90.20% of digital full scale** in both PCM
formats. With the pilot fields zeroed in the emulator, the largest peak
across the test signals fell to about 89.20%. Neither result bounds
arbitrary audio.

Each channel's level mattered before the DSP applied a common gain.
With one 2 kHz input held at full scale, halving the other channel's
threshold had no measurable effect on the louder tone when the other
input was silent. At three quarters of full scale on the other input,
the louder output fell to about two thirds of its original level.
With equal inputs it fell to half. Both outputs retained their relative
levels. Using the lower threshold as a fixed stereo volume cap would
miss this behavior.

The [supply table](#factory-supply-and-die-temperature-limiter) also
changes which limit wins. At a simulated 3 V, doubling the modeled
full-scale voltages halved the output. At 4 V, halving those voltages
raised the output from 18,285 to 29,385 counts. The amplitude limit
prevented the doubling seen at 3 V.

The factory attack and release fields for this gain stage are **0 and
100** at words 67 and 68 of `0x08001532`. A simulated fall from 4 V
to 3 V reduced the internal gain in the first 1 ms update. The output
still ramped during that block. On return to 4 V the gain recovered
66.9% of the drop after 50 updates, 89.0% after 100 and 98.8% after
200. These measurements describe a limiter with valid synthetic
feedback. They do not establish a timeout on lost feedback, an
amplifier shutdown time or a safe Linux volume.

#### How the factory DSP measures amplitude

The [Linux speaker filter](build-validation.md#limiting-the-mix-on-the-pz13)
borrows the threshold and recovery rate. It measures the mixed samples
after EQ. Reproducing the factory detector would also require the two
internal signals described below.

**December 21, offline.** The PZ13 applies its 0.901 threshold to
peaks inside the speaker processor. The same peak at the application
input produced three different gain targets in the [detector tests](build-validation.md#amplitude-detector-replay).
With no supply packets and the original 16-bit stereo profile, the
last 50 ms of each 250 ms step gave the following results.

| 2 kHz stimulus | Absolute input peak in counts | Gain target | Largest output sample as a fraction of full scale |
| --- | ---: | ---: | ---: |
| Cosine | 32,767 | 0.906 | 0.901 |
| Square wave | 32,767 | 0.574 | 0.902 |
| Alternating impulses 12 samples apart | 32,767 | 1.000 | 0.646 |

For each speaker, the DSP finds the maximum absolute value in each
of two internal 48-sample arrays every millisecond. It compares these
two peaks with six retained values. Only the first new peak enters
the next six-value history. In the tested mode the following rule
reproduced the target before smoothing, with history initialized to
zero. The two arrays belong to one channel. They are processed signals,
distinct from the application's left and right PCM buffers.

```text
peak = max(history[0..5], first_peak, second_peak)
history = history[1..5] followed by first_peak
limit = min(amplitude_threshold, 10^(supply_limit_dB / 20))
target = 1 if peak <= limit else limit / peak
```

The supply term here comes from the active [mode 1 table calculation](#how-the-supply-limit-links-both-speakers).
The DSP smooths the target on each side and uses the smaller gain
for both. Across 48,000 channel decisions with changing synthetic
supplies, the maximum target error was below 0.0000001. This result
uses the DSP's internal peaks and supply limit as inputs. A subsequent
[crossover replay](#rebuilding-the-detector-inputs) predicted the peaks
from module input PCM and the DSP's excursion target. Obtaining the
control inputs from live sensors remains open.
An output cap of 90.1% in PipeWire would miss the waveform dependence,
the supply response and the [effect of missing excursion records](#factory-thermal-and-excursion-controls-in-emulation).

#### Rebuilding the detector inputs

**December 21, offline.** The factory DSP can reduce bass while leaving
the separate amplitude gain at unity. In a [12-frequency replay](build-validation.md#speaker-band-split-and-excursion-gain)
with 16,000-count sine peaks, the final 50 ms at 500 Hz gave a low-band
gain of 0.428 and an amplitude gain of 1. At 2 kHz both gains were 1.
This frequency dependence follows the signal and speaker model. No
content classifier entered the calculation.

The playback module high-pass filters the input at about 100 Hz.
Two all-pass paths then give the low band by half-sum and the high
band by half-difference. The two modeled magnitudes cross near
1.86 kHz. The
gain for the low band responds to the two modeled travel limits.
For example, at 500 Hz and 4,000 counts, halving just the first
limit changed this gain from 1 to 0.742. Halving just the second
changed it to 0.889. Both sides shared the result.

For each channel, call the filtered blocks `H` and `L` and the smoothed
low-band gain `k`. The amplitude detector sees these two arrays.

```text
first[t]  = H[t−1] + k[t] × L[t−1]
second[t] = H[t]   + k[t] × L[t]
```

Both use the **current** gain. Reusing the previous block's mix
introduces errors when the low-band gain changes. The
[crossfade](#how-the-gain-changes-within-a-millisecond) uses the result
after the separate amplitude gain has been applied. A fixed EQ or
full-band compressor alone cannot reproduce this sequence. This first
test supplied the DSP's excursion target and supply limit. The
[combined replay](#predicting-both-gains-from-feedback) derives both.

#### Predicting both gains from feedback

**December 21, offline.** With the stereo profile, playback samples,
the 76-byte excursion message and simulated supply and die readings,
we reproduced the two linked gains without reading either target
from the playback processor. The [ten runs](build-validation.md#combined-speaker-model-replay)
used cool synthetic feedback and included changes in supply and
the first speaker's travel setting.

The motion filter runs at 24 kHz on alternate low-band samples.
For channel index `c` starting at zero, take `r, g, b, k` from
words `2 + 9c` through `5 + 9c` of the message in Q24. Add dynamic
profile word `97 + 78c` in Q24 to `r`. Use words `101 + 78c` in Q24
and `98 + 78c` in Q27 for `m` and `u`. Here `k` is a model parameter,
distinct from the low-band gain above. The replay used the following
biquad with denominator coefficients in subtractive feedback form.

```text
D  = r × (2304m + 48b + k) + 48g²
b0 = b2 = u × g / D
b1 = 2 × b0
a1 = 2r × (k − 2304m) / D
a2 = (r × (2304m − 48b + k) − 48g²) / D
```

One pass projects existing motion from saved state and the previous
block's remaining contribution followed by 24 zeros. A second starts
at zero with the rising part of the previous low band and all 24 new
samples. Their last 24 pairs give the [travel constraints](#checking-a-modeled-travel-request-offline).
Only after calculating both linked gains does the model advance its
state by **24 samples**. It scales the new contribution by the product
of the two gains and retains the falling part for the next update.

This predicts a particular DSP calculation. The sensor messages
were synthetic and independent of playback. Real input calibration,
the response to missing readings and physical travel remain separate
checks. The [gain floor](build-validation.md#bass-gain-floor-and-travel-reports)
can still override a smaller modeled travel request.

#### How the gain changes within a millisecond

**December 21, offline.** A zero attack setting changes the target
immediately, but the [factory overlap test](build-validation.md#gain-window-replay)
showed how the DSP blends two blocks to make that change audible.
For each side let `A` and `B` be the two internal 48-sample arrays
after multiplication by the linked gain. For sample `i` from 0 to 47
the following reproduces the output of this processing stage.

```text
w = round(65536 × sin²(π × (i + 0.5) / 96)) / 65536
output[t,i] = w × A[t,i] + (1 − w) × B[t−1,i]
```

The new block's weight rises from 0.027% to 99.973%. Even with an
immediate reduction in both gain calculations, the first samples
still contain the previous contribution. This is an intermediate
signal. The formula alone cannot predict an amplifier terminal peak.

The release coefficient of 0.02183762 per ms gives a time constant
of 45.291 ms, consistent with the [short dip fit](#supply-dips-shorter-than-a-linux-capture-period).
Keep **two independent gain histories**. When only the second supply
fell from 4 to 3 V for 1 ms, the second gain controlled both outputs
for 92 ms. The first gain then became the lower one again, and the
linked gain matched the steady control. A single release applied to
the minimum target would miss that handoff.

#### Factory supply and die-temperature limiter

**December 21, offline.** The Windows package contains a second
amplitude control. The PZ13 DSP uses a table indexed by supply voltage,
amplifier die temperature and load when given the factory CPS selectors.
The table can reduce the signal below the [0.901 full-scale
threshold](#factory-amplitude-and-power-limits). Its temperature input
is separate from the estimated voice-coil temperature.

At speaker protection instance `0x411a`, default record `0x08001258`
selects mode 1 with smoothing off and zero margin. Record `0x0800134a`
enables the fine table. For the three load references (4, 6 and 8 Ω)
there are 14 temperature rows and 13 voltage columns each. The DSP
replaces the nine-column lookup with this one. See the AudioReach
[CPS settings](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L373-L418)
and [fine table](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L1787-L1825).
The IDs differ between revisions. The [board DSP replay](build-validation.md#factory-supply-limiter-replay)
confirmed the field mapping and which table changes output.

With a 2 kHz full-scale sine, cool speaker feedback and 30 °C die inputs,
the final 100 ms gave the following results. Both channels had the same
fundamental. Voltages here are synthetic inputs to the lookup.

| Supply input on both sides | Fundamental, 16-bit counts | Relative to CPS off |
| --- | ---: | ---: |
| 3.00 V | 10,301 | −9.11 dB |
| 3.69 V | 13,614 | −6.68 dB |
| 4.00 V | 18,288 | −4.12 dB |
| 0 V, invalid | 29,385 | 0 dB |

Two invalid supply inputs removed the extra attenuation in this test.
With only one invalid input the other channel still limited the pair.
At exactly 130 °C the lookup selected its coldest row. For 3 V the
resulting output rose 4.84 dB above both adjacent floating-point cases.
These tests injected values directly into model state. They do not
establish which values the sensor can report, what Windows sends on
telemetry loss or what the physical amplifier would allow. A Linux
implementation should handle invalid data and the upper endpoint
explicitly.

The [packet decoder replay](#loss-of-supply-and-die-temperature-feedback)
subsequently ruled out exactly 130 °C for the tested 10-bit input path.

The same package carries a [CPS2 record](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_rx.h#L2130-L2249)
at `0x0800150e`. Every channel block matched across the default and
four tagged profiles. The modeled supply is 3S, with 3 V minimum per
cell, 4 A peak battery current and 3 A throttled boost current per
channel, 0.137 Ω series resistance and 80% amplifier efficiency. It
specifies 8.32 V throttle, 15.5 V maximum supply and **12 W instantaneous**
power. Clip parameters specify 0 ms attack, 1 s release, 6 s hold,
−2 dB per frame and −3 dB maximum attenuation.

The DSP accepted these fields, but mode 1 took the table branch.
Changing 12 W to 4 W left the measured output identical. Neither the
3S setting nor the 12 W value establishes the hardware configuration
or a loudspeaker rating. The Windows host could select a different
mode at runtime. No live Windows trace or electrical measurement was made.

#### When the supply table wins

**December 21, offline.** The highest of the 546 signed entries in
the active fine table is **16.5 dBV**. After the pilot reserve, the
two modeled full-scale references are 19.6623 and 19.7446 dBV.
At the highest entry the [supply calculation](#how-the-supply-limit-links-both-speakers)
therefore gives **0.69484 and 0.68829** of internal full scale.
Reaching the static 0.901 threshold would require 18.7568 and
18.8391 dBV. These comparisons assume the stereo profile, mode 1,
valid in-range inputs and zero margin. They describe the value
fed to the peak detector. They do not bound the final PCM samples
or the voltage at either speaker.

The [load and threshold replay](build-validation.md#load-and-amplitude-threshold-cross-check)
held the die input near 30 °C. With the original modeled loads,
lowering both static thresholds to 0.750 left every stereo sample
unchanged at 3, 3.5, 4 and 5 V. At 0.4505, the two higher supplies
produced the same reduced fundamental. The two lower supplies
still produced the original samples.

| Synthetic supply | Original modeled loads | Both loads forced to 8 Ω | Original loads with threshold 0.4505 |
| --- | ---: | ---: | ---: |
| 3 V | 10,297 | 10,639 | 10,297 |
| 3.5 V | 13,152 | 13,449 | 13,152 |
| 4 V | 18,285 | 20,051 | 14,693 |
| 5 V | 22,327 | 22,448 | 14,693 |

Values are 2 kHz fundamental amplitudes in 16-bit counts on each
output. Using the [board's nominal 8 Ω](#which-supply-profile-fits-the-pz13)
for both inputs would overpredict the 4 V output by 0.80 dB.
The first channel supplied the tighter limit at all four points in
the original simulation. With both loads fixed at 8 Ω the second
did. A Linux comparison needs both load estimates and both supply
feeds. The observed selector 3 is a configuration index, independent
of the synthetic 3 V test point. No Linux gain change follows from
these results.

#### Loss of supply and die-temperature feedback

**December 21, offline.** The factory receiver can keep using an old
gain limit after the amplifier supply feed stops. It also accepts
some invalid measurements that release attenuation. The
[receiver tests](build-validation.md#cps-packet-and-counter-replay)
kept coil temperature and excursion updates running. This isolates
the separate CPS feed from the voltage/current sensing path.

| Synthetic input after 100 ms | Effect on the 2 kHz tone |
| --- | --- |
| Fresh 4 V readings continue | 18,285 counts per channel |
| Link disconnected or the two slots frozen at 4 V | Same output digest as continuous 4 V through the next 6.9 seconds |
| Fresh 3 V replaces 4 V | 10,297 counts, about 5 dB lower |
| Each 24-word block has one zero die-temperature code per side, supply stays at 4 V | 29,380 counts, near the result without supply feedback |

The receiver picks the larger of two signed counters. Equal values
skip the update. It accepted a changed payload with unchanged unequal
counters and even with both counters going backwards. A synthetic
stale slot ahead of the live slot delayed the lower limit by 100 ms
in both PCM formats. That delay came from the test counters. It is
not a firmware timeout.

For Linux, check progress at the source and the validity of both
measurements independently. An advancing packet count alone can
accompany a failed sensor. Identical measurements can also be
legitimate. Never use zero as a fallback for an unknown supply or
temperature. Windows host supervision and physical cutoff remain
unverified.

**December 22.** The [three playback reports](build-validation.md#which-playback-reports-reveal-a-supply-change)
could distinguish two ordered supply steps only when the limiter
reduced the signal in a disconnected simulation. Even then a frozen
producer, a disconnected link and a steady supply gave identical
reports. A driver cannot rely on the playback report counter or gain
as a heartbeat for the supply feed. This rules out another quiet
speaker test for that purpose.

#### How the supply limit links both speakers

**December 21, offline.** In the [stereo replay](build-validation.md#stereo-supply-limit-and-partial-inputs)
the DSP computed a limit for each side and applied the lower gain
to both. A supply drop on either channel could therefore reduce both
outputs. The channels below refer to DSP order. Their correspondence
to the physical amplifier IDs in Windows is still unknown.

| Synthetic supply, first / second | 2 kHz fundamental on each output, 16-bit counts |
| --- | ---: |
| 4 / 4 V | 18,284 |
| 3.75 / 3.75 V | 15,685 |
| 4 / 3.5 V | 13,324 |
| 3.5 / 4 V or 3.5 / 3.5 V | 13,152 |
| 4 / 3 V | 10,509 |
| 3 / 4 V or 3 / 3 V | 10,297 |

The difference on swapping sides persisted for two seconds. Two
inputs accounted for it. The excursion message supplied the modeled
load used by the fine table. The playback profile supplied the voltage
scale. Swapping both reversed the difference. Equalizing both removed
it. Changing the two initial calibration resistances alone did not
reverse the difference.

For mode 1 with valid readings and zero margin, the measured internal
limit in dB was
`table_dB − 20 log10(V_FS × (1 − pilot) / √2)`, with the voltage
scale expressed in volts. The [pilot fractions](#pilot-on-the-other-speaker)
are 2,621 / 2¹⁸ on each side. That leaves modeled peak scales of
13.60285 and 13.73241 V for this calculation. The DSP also takes the
minimum with the [0.901 amplitude threshold](#factory-amplitude-and-power-limits).
This equation describes an intermediate limit. Other processing and
the added pilot affect the emitted samples.

**A new stereo packet can contain old readings.** The factory DSP
router retained the previous tail when a channel supplied fewer than
24 words. When the second input delivered only one 3 V reading after
4 V, the receiver averaged it with 23 old readings. The output matched
the steady 4 V control sample for sample. A full second input at 3 V
would have reduced both channels by 4.81 dB. A zero-length second
input also left the 4 V result unchanged as the counter advanced.

Check the original length of **each** input before the router copies
it. After publication the same words can come from a completely valid
block. The offline check could distinguish the two at the input only.
There is no verified Linux source for these stereo supply and die
readings yet. No test established that Windows sends short blocks or
that the hardware behaves this way on a physical fault.

The [offline reader checks](build-validation.md#checking-sensor-freshness)
also found that a single field can repeat while every stereo block
looks different. Check the supply and die codes on each side before
averaging. Repetition warrants investigation. A constant sensor can
produce the same pattern.

#### Supply dips shorter than a Linux capture period

**December 21, offline.** A 20 ms supply average loses information
the factory limiter uses. In the [timing replay](build-validation.md#brief-supply-dip-replay),
one channel dropped from 4 to 3 V for 1 ms while the other stayed at
4 V. The gain applied to both channels fell by **4.99 dB** in the
first affected millisecond. Distributing the same 24 low samples
across 20 ms gave a peak reduction of only **0.24 dB**. Both cases
had a 3.95 V mean over that period and the same minimum.

Even the boundary between milliseconds mattered. Splitting the dip
evenly between two DSP blocks reduced the effect to 2.86 dB. For the
aligned dip the reduction was still 2.86 dB at 20 ms and 0.43 dB at
100 ms. The gain recovered with an estimated 45.29 ms time constant
under this stimulus.

For offline comparison preserve the order of all 24 words per side
per millisecond and establish the DSP frame boundary. A host receiving
20 ms batches can reconstruct earlier events but cannot react to the
first millisecond of a new dip from that batch alone. No test here
establishes electrical response time or authorizes higher output.

#### One master port for two supply feeds

**December 21, offline driver replay and read-only Linux check.**
Windows codec table rows 13 and 14 describe two amplifiers on
**one SoundWire master port**. The [emulated configuration routine](build-validation.md#shared-soundwire-port-on-the-pz13)
skips master programming for row 14 but still configures the second
peripheral. Replaying the caller with controller revision `0x02000000`
selected the following rows by fixed device ID. Reversing discovery
order and swapping bus addresses left these assignments intact.

| Linux name | Fixed ID | Row | Master | Peripheral port | First offset | Word length |
| --- | ---: | ---: | --- | ---: | ---: | ---: |
| SpkrLeft | 0 | 13 | 13, mask 3 | 6 | 0 | 25 bits |
| SpkrRight | 1 | 14 | No additional master write | 6 | 25 | 25 bits |

Both requests specify 24 kHz and interval code 799. The same caller
skipped both supply rows on revision `0x01060000`. The later
[CPS1221 check](build-validation.md#cps1221-on-the-tablet) read
`0x02000000` from the PZ13 controller. These results do not establish the order of Windows calibration
records or which DSP input receives each amplifier's data.

**A successful setup can hide a failed write.** In each of four
[offline fault tests](build-validation.md#speaker-feedback-setup-and-error-returns),
the Windows setup routine reported success for 19 of 20 individual
write failures. Only failure of the last write surfaced. Other firmware
or driver checks may still catch errors. For Linux, require both fixed
IDs and validate both live inputs independently before trusting the
[supply limit](#factory-supply-and-die-temperature-limiter).

On vird1220 the running tree had nine outputs, four inputs and
both sixth ports mapped to 13. Keep the master mapping. The pinned
Linux allocator rejects a fixed port equal to the port count. The
[review patch](../patches/49-soundwire-qcom-shared-ports.patch)
handles a shared capture reservation in a host test. It rejects the
current attempt to carry that input in a playback stream.

Allocation alone cannot deliver the readings. Linux copies one first
offset to both devices. The codec declares a simple port with fixed
word length, so the core omits the high interval byte, horizontal
control and word length writes seen in the Windows routine. The
diagnostic VI capture uses a different port. A CPS capture route
would also need to connect the speaker macro to TX2.

The Windows routine requests 3 at master offset `0x1d54`. The
[related Qualcomm controller](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/soc/swr-mstr-ctrl.c#L837-L861)
uses 3 to enable a PCM port and skips this step for PDM.
Its [register formula](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/soc/swr-mstr-registers.h#L122-L127)
gives `0x1d54` for port 13 and `0x1754` for port 7. Windows also
requested 3 at the latter offset in the PBR control case. The pinned
controller lacks this PCM setup. Neither its reset state nor the
effect of that difference on active PBR has been measured. Do not
infer protection from a mixer switch or change the live settings
based on these requests.

The [capture experiment](build-validation.md#pz13-supply-capture-transport)
uses a dedicated PCM stream for the pair. It assigns offsets by fixed
ID, sets the controller PCM mode, and gives each amplifier a writable
full port for capture. The emulated requests now agree on all 20
values in the Windows table. Linux additionally updates the port
control and clears the second offset on each amplifier. The order of
writes differs. The [live capture](#reading-the-two-supply-channels)
subsequently distinguished the two amplifier outputs.

#### Separate DSP inputs for speaker feedback

**December 21, offline.** The PZ13 factory graph routes voltage and
current (VI) independently of supply voltage and amplifier die
temperature (CPS). Both inputs carry two 32-bit words per sample time.
The [Linux command test](build-validation.md#two-speaker-feedback-graphs)
reproduced the four endpoint parameters that Linux sends for each
input. The different interface indices matter even when both channel
masks are 3.

| Feed | Factory path, instance IDs in hex | WSA DMA | Rate | Bytes per ms |
| --- | --- | --- | ---: | ---: |
| VI | `411b → 411e → 4121` | TX0, index 1 | 8 kHz | 64 |
| CPS | `411d → 411f → 4122 → 4123` | TX2, index 3 | 24 kHz | 192 |

In all 15 matching connection records the two paths end in separate
control links to speaker protection instance `411a`. The
[channel router](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/mux_demux_api.h)
at `4122` requests input 0 to output 0 and input 1 to output 1,
with 32-bit Q31 output. There is no swap in this configuration.
The ordering and alignment of words coming **into** TX2 from the
[shared SoundWire port](#one-master-port-for-two-supply-feeds) remain
unmeasured. The records alone cannot show that all bits arrive intact.

The Linux test graphs send each feed to its own shared-memory reader.
They omit the factory processing modules. This gives a way to inspect
the inputs without enabling the limiter. The public series has no
TX2 link, the WSA macro lacks the CPS interface, and the amplifier
driver treats its sixth port as a sink. The stock capture path also
excludes the required sample format and rate. Do not reuse the VI
input or infer valid CPS readings from successful DSP configuration.

The [TX2 link proposal](build-validation.md#pz13-tx2-capture-link)
connects both amplifier sources to SoundWire pin 12 (port 13)
and the primary WSA macro. The [revised dual fixture](build-validation.md#keeping-both-microphone-inputs-with-speaker-feedback)
uses MultiMedia7 for VI and MultiMedia8 for CPS, leaving both microphone
inputs available. The running CPS diagnostic still lacks a TX0 link.
The macro supplies the clock and reports a two-bit mask. The DSP
channel map takes two entries, 1 and 2. Startup reliability remains open.

The [shutdown experiment](build-validation.md#pz13-supply-capture-shutdown)
found a separate problem in the proposed capture path. The port 13
PCM mode at `0x1d54` spans both banks. Updating transport parameters
can set it again during teardown or while starting playback. A
[related Qualcomm controller driver](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/soc/swr-mstr-ctrl.c#L1409-L1413)
disables the mode when the last channel closes. Review 55 requires
an idle baseline, detaches the capture master before clearing the mode
and checks both banks. The PZ13 register's reset value and readback
semantics still need confirmation. This is a Linux cleanup proposal.
It does not establish how Windows stops the amplifiers.

The [PCM experiment](build-validation.md#dual-feedback-pcm-constraints)
matched both rates to 20 ms blocks. A 480-frame step suits CPS but
would stretch VI to 60 ms. The proposed driver checks the route before
SoundWire startup and prevents changes to its AudioReach mixer while
either endpoint is open. Linux can update a route without reopening the
frontend, so a check at open alone would miss that change.

The [reply experiment](build-validation.md#packed-feedback-reply-validation)
tracked each feed separately. A buffer address can recur across ring
wraps or after reopening. A distinct token per request caught replies
for old uses of the same slot. The proposed driver waits until the
application consumes a complete block before reissuing its read.
The [earlier VI tests](#twenty-millisecond-feedback-on-vi201220)
used a separate diagnostic driver. Fresh reply headers could still carry old samples,
and the VI waveform checks cannot establish CPS freshness.

#### Reading the two supply channels

**Installed PipeWire path.** The [two-player check](build-validation.md#speaker-supply-readings-during-pipewire-playback)
found both supply feeds active through a gap between applications
and for about five seconds after the last player exited. A diagnostic
reader keyed to application lifetimes would lose this interval.
Track the hardware stream through idle and close. Nonzero readings
alone cannot verify amplifier output or sensor freshness.

**December 21, CPS1221.** Starting TX2 alone returned zeros. Digital
silence on the speaker PCM made both supply and die codes appear.
They returned to zero after playback ended. This permits a sensor
check before audible playback, provided startup succeeds.

The [timed register comparison](build-validation.md#cps1221-on-the-tablet)
supports two planes in each complete 20 ms period, despite ALSA
reporting interleaved access. The first 480 little-endian words
correspond to fixed amplifier ID 0 (SpkrLeft) and the next 480 to
ID 1 (SpkrRight). Bits 0–9 tracked VBAT_DOUT and bits 10–19 tracked
TEMP_DOUT. Neither voltage input register matched the feed in the
54 timed comparisons without the controller dump. Keep the distinction
between the Linux amplifier IDs and the unconfirmed order of the
two factory calibration records. On the [second diagnostic boot](build-validation.md#cpsd1221-startup-diagnostics)
the two fields agreed together in 265 of 270 reads and never agreed
together with IDs reversed. A die code by itself matched the other
amplifier 48 times. Use both fields when comparing assignments.

Applying the [emulated decoder](build-validation.md#cps-packet-and-counter-replay)
to 55 steady periods gave minimum one-ms mean supplies of 4.215 and
4.226 V and maximum one-ms reduced die readings of 36.80 and 36.48 °C.
All 24 window phases gave the same extrema. These are model conversions
for this run. Die readings cannot substitute for speaker coil temperature.

In 48 and 54 of those 55 periods respectively, the entire supply
field matched a period among the previous eight. Die codes repeated
in 49 and 48. A rule that trips on an identical period would stop
ordinary silence. A fresh message alone cannot rule out frozen values.
The 20 ms delivery interval also exceeds the [factory supply response
time in replay](#supply-dips-shorter-than-a-linux-capture-period).
Keep this path diagnostic. No speaker limits changed.

To detect [incomplete writes](build-validation.md#incomplete-supply-buffer-writes),
review 52 marks each free supply slot before the DSP receives it.
This separates an untouched halfword from a fresh write of the same
value. The [revised marker](build-validation.md#bounding-a-missing-supply-byte)
leaves one ambiguous active supply code. The offline lookup covers
its whole possible range. The voltage and current stream allows
both marker halfwords, so it cannot use the same check.
A sensor frozen upstream of a complete
write remains indistinguishable from a steady reading.

#### Confirming both ends of the feedback graph

The Linux capture front end receives buffers. A separate back end
starts the sensor interface. Each has its own DSP graph. Testing the
data replies alone missed a problem in the graph commands. In the
[control replay](build-validation.md#feedback-graph-commands), Linux
continued after a missing OPEN reply, then requested CLOSE on an
unconfirmed graph. A missing CLOSE reply also allowed a fresh open.
The back end already returned START errors. Its shutdown callback can
log a STOP error but cannot return one.

Review 56 marks the graph pair on validated mixer selection. This
avoids classifying a microphone as a sensor by its front-end number.
Each diagnostic graph command gets a distinct token. A refusal of
OPEN releases the local reservation without sending CLOSE. A timeout
on OPEN blocks another diagnostic open because ownership is unknown.
An unconfirmed START on an opened graph prompts a separate STOP.
A failed STOP or CLOSE also blocks both diagnostic paths for the
lifetime of the APM instance. An already opened peer can still issue
its own STOP and CLOSE. Releasing the local graph object does not
establish that the DSP released its fixed buffer.

The test needs the DSP to echo the control token and endpoint fields.
The older data buffer echo tests covered different commands. A silent
hardware trial would have to verify both endpoints through close,
including disposal of the final read, before treating the supply words
as usable. No command acknowledgment independently measures the
amplifier output.

#### Windows speaker gain and boost requests

**December 21, offline.** The tablet's Windows codec configuration
selects internal boost. With selector 1–6 and successful WSA884x setup this
changes the request for register `0x3091` from `0xd4` to **`0x44`**.
The saved Linux speaker profile enables PBR on both amplifiers.
Linux requests **`0x54`** at speaker power-up. Both final requests
clear bit 7, the current-limit override. Bits 6–2 differ.

| Path | Byte | Override | Current-limit field |
| --- | --- | --- | --- |
| Windows intermediate request or Linux speaker with PBR off | `d4` | 1 | `15` |
| Windows after internal-boost selection | `44` | 0 | `11` |
| Linux speaker with PBR on | `54` | 0 | `15` |

Bytes and fields are hexadecimal. The [related Qualcomm driver](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L1441-L1460)
uses fields `15`, `11` and `0d` for its 1S, 2S and 3S supply
configurations with PBR enabled. This comparison does not identify
the PZ13 amplifier supply or convert these codes to amperes. The
effect of the field with override clear remains unverified.

For 21 dB and 8 Ω the Linux driver also requests the same 15
`CLSH_VTH` thresholds as the related driver's 1S table. Both the 2S
and 3S sequences differ in 14 positions. The [Qualcomm configuration
check](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L1132-L1151)
uses `VPHX_SYS_EN_STATUS` at `0x3501`. A [separate check on the
tablet](#which-supply-profile-fits-the-pz13) returned 3 on both sides.

The [board driver data](#speaker-channel-identities) also explains
the codec's sensing record. Under the same two keys, parameter
`0x08000022` carries two different fields ending in `0006`.

| Windows field | Two routes | Four routes | Codec use |
| --- | ---: | ---: | --- |
| `0x10100006` | 42 | 27 | Record `0x33`, sensing and compander setup |
| `0x10040006` | −2 | −3 | Record `0x1b`, receive volume fields |

With 42 the start routine skips the current-sense gain write and
requests `0x87` for voltage sensing. With 27 it uses the load index
for current sensing and requests `0x47` for voltage sensing. The
trace code shifts 42 right by one, consistent with Linux's 21 dB
system-gain example. The driver stores the unshifted value. Neither
42 nor 27 directly sets the amplifier volume. The RX path splits
−2 into `ff` and bit 0, and −3 into `fe` and bit 1.

The [ASUS format and key replay](build-validation.md#selecting-the-windows-speaker-gain-table)
selects **42 and −2** with the supplied settings. The endpoint
declares two channels and no internal channel override. The receive
request is −1 dB, 1.5 dB above the −2.5 dB observed on the Linux
macro. This does not establish a 1.5 dB acoustic difference.
Neither value describes the separate −7 dB multiplier in the
installed Linux equalizer. Live Windows changes remain unknown.

The [offline comparison](build-validation.md#windows-boost-and-gain-selection)
found a further difference. Windows setup requests `0x00` at
`DRE_CTL_1` (`0x34b1`). With the saved PA Volume of 2 and compander
enabled, Linux requests `0x3a` at power-up, `0x3b` on unmute and
`0x3a` on mute. Bit 0 enables register gain control. The idle
Linux cache agreed with the muted byte. During the [silent Linux
repeat](build-validation.md#vird1220-silent-timing-repeat) both
amplifiers read back `0x3b`. The [ALSA conversion](build-validation.md#comparing-the-pa-control-with-the-physical-gain-readings)
maps the saved control value of 2 to register code 29. Its −6 dB
label cannot establish the amplifier's physical gain. The quiet
16-count pulse agreed with the stereo model within 0.05 dB.
The [Windows write scan](build-validation.md#windows-gain-register-write-scan)
traced caller-supplied writes to a general device request and the
ADIE real-time calibration service. Neither path showed an automatic
gain change during playback. The [combined Windows startup replay](build-validation.md#windows-speaker-startup-and-battery-limiting)
also left the byte at zero through two complete cycles. A separate
board flag selected battery-aware attenuation on both channels
before unmute. That flag did not change the gain table. This is
a second difference from Linux, which had both channel enables
for battery attenuation clear. Neither the selected mode nor the
gain table establishes the physical Windows gain.
Do not transfer the [modeled peak
voltages](#factory-amplitude-and-power-limits) to Linux or change the
gain and boost settings on the strength of these requests.

#### Which supply profile fits the PZ13?

**December 21.** The Windows codec's board record sets a supply
selector ceiling of **3** and a nominal load of **8 Ω**. Both
amplifiers on Linux returned status **3** before the first write and
while playing digital silence. The [driver trace and measurement](build-validation.md#supply-selector-and-silent-readback)
therefore point to selector 3 as the first Windows configuration to
model. This is one unloaded observation after Linux setup. It cannot
establish the voltage at the speaker, the battery wiring or what
Windows read earlier during initialization.

Windows uses the smaller of the configured ceiling and a status byte.
The byte starts at 3. A failed read can leave it untouched and the
caller ignores the error. Observing selector 3 alone would therefore
be ambiguous. A successful read of zero instead takes an error path.
Keep failed reads distinct from valid samples in any Linux comparison.

| Control | Windows request with selector 3 | Linux speaker path | Evidence |
| --- | --- | --- | --- |
| Supply and auxiliary gain, `0x3504` | `e1` | `1d` | Write requests, auxiliary codes 8 and 7 |
| Class H control, `0x34d0` | `00` setup, `67` enable, `00` disable | `67` | Compare at enable |
| Class H headroom, `0x34d2` | `13` | `0c` | Linux active readback and suspended cache |
| Class H soft maximum, `0x34d6` | `ff` | `f5` | Linux active readback and suspended cache |
| Brownout 1, `0x3003` | `22` | `22` | Linux active readback and suspended cache |
| Brownout 2, `0x3004` | `44` | `66` | Linux active readback and suspended cache |
| Current limit, `0x3091` | `44` | `54` | Internal boost versus Linux PBR, active Linux readback |

All register bytes are hexadecimal. The [callback and cache comparison](build-validation.md#amplifier-setup-and-repeated-enables)
corrected a comparison of two different brownout registers. The
Linux active check read the second one. The related Qualcomm source
calls auxiliary code 8 `PA_AUX_7P5_DB`. Its corresponding minimum
gain code is 9. Windows requests minimum code 14, the same as Linux.
Treating the auxiliary label as a 7.5 dB change in overall playback
gain would ignore that difference. The Linux driver also chooses the
write-only control independently of the Windows selector. Copying a
single byte would change multiple fields.

The amplifier soft maximum and the [DSP amplitude threshold](#factory-amplitude-and-power-limits)
operate at different points in the signal path. There is no verified
conversion from the Class H byte to a speaker voltage. In [matched
DSP trials](build-validation.md#quiet-and-full-scale-supply-comparison)
at the earlier 96-count test level, switching the supply limiter off
or selecting either synthetic supply produced identical samples.
The louder emulator controls diverged. Quiet feedback therefore
constrains the combined gain but cannot verify the upper limit.
Keep the current Linux settings.

#### Checking the factory gain model against Linux

**December 23 update.** The [level swap on FLOW1223-w](build-validation.md#inline-speaker-processing-on-flow1223-w)
reproduced the quiet gain below at 48 counts. At 328 counts, both
voltage and current fell by about 3 dB on that channel by 125 ms.
This also happened with the DSP pilot absent. The two gain states
are consistent with a level-dependent stage in the playback or
measurement path. The exact gain at the coil is unresolved. Keep
this effect separate from the fixed digital trim in the Linux EQ.

The [FLOW1223-c trace](build-validation.md#stock-pipewire-through-the-onboard-speaker-processor)
separated the 40 Hz pilot from the 800 and 1,200 Hz test signals.
All three fell together without a Linux register write during the
pulses. With the compander port enabled, the Linux codec selects
compander gain at power-up and then selects register gain at unmute.
Windows requests zero at initialization. The [microphone
check](build-validation.md#checking-the-gain-step-with-the-built-in-microphones)
also measured the drop at both test pitches with a median of
3.04 dB at 96 counts, compared with a change of only 0.04 dB at
16 counts. A change confined to electrical sensing cannot explain
both results. The digital compander may expect an amplifier gain
change that never occurs. A [later channel comparison](build-validation.md#isolating-the-3-db-step-on-each-speaker)
localized the change to the individual compander paths. Adding a
fixed 3 dB would also boost the start of each burst and the quieter
control tones, where we did not measure this reduction.

In a [playback test with the saved references](build-validation.md#speaker-gain-during-a-calibrated-stereo-listen),
the gain inferred from the pilot followed two more predictions.
The 36, 30 and 18 half-step values imply successive decreases
of 3 and 6 dB. Each channel showed those differences, and its
program energy changed with its pilot. The left channel reached
the lower state about 215 ms earlier than the right at the first
music drop. A common volume change alone cannot account for that
interval. The pilot and program share the output path after mixing.
This measurement cannot separate the digital gain from its analog
counterpart or establish what the listener heard on a different boot.

The [repeat on external power](build-validation.md#checking-audio-startup-order-and-active-amplifier-settings)
reproduced all 25 low intervals per side and the same 215 ms separation.
On both amplifiers the delay and offset byte at `0x34b0` read `f0`.
The gain selection at `0x34b1` read `3b`, with register gain selected
and code 29. This held across samples of all three levels. The reads
support testing the interaction of the digital compander and analog
gain selection. They do not justify changing either amplifier.
In a [simulated load](build-validation.md#replaying-measured-gain-changes-with-simulated-hot-loads),
the three levels improved the match to the electrical measurements
and affected how fast the thermal algorithm reduced output.

On the original Linux timing, each compander contributed about
18 dB at first and 15 dB after the change, measured using the DSP
pilot with the amplifier gain override set. The remaining channel
continued to show the step when only its partner was switched off.
The [upstream UCM change](https://github.com/alsa-project/alsa-ucm-conf/commit/61747175343afaf0749b91d9f323fa4a0405a901)
disables the digital companders after reports of exaggerated attacks.
On this tablet that approach would give up significant gain. The
experiment left one channel on at all times because the macro
driver also uses the pair to set the shared half-step controls.
It measured neither a full UCM replacement nor Windows playback.

The factory [voltage and current checks](build-validation.md#when-the-factory-processor-accepts-a-reading)
explain a second cost. With the pilot scaled to the weaker measurement,
both cool models still gave fresh resistance readings. Raising either
modeled resistance to represent 100 °C reduced current enough to
lose updates on that side. The processor still returned a temperature.
At the two higher measured levels it kept accepting updates. Retain
the reviewed profile and check both signals after any gain change.

In a [single higher-level comparison](build-validation.md#earlier-gain-change-at-384-counts),
doubling the input from 192 to 384 counts brought the step forward
from about 65 to 40 ms. After it settled, the test tones increased
by 6.00–6.04 dB and the pilot changed by less than 0.03 dB. This is
consistent with reaching the same gain state sooner. The original
right-channel mean check failed. The changing pilot can account for
the size of the shift, but the saved magnitudes cannot rule out a
real offset. No retry or increase in the everyday playback limit.

The [gain and recovery check](build-validation.md#measuring-the-speaker-gain-by-level)
found the lower state still present after 40 ms of silence. A 290 ms
gap restored the higher starting level. On a 16–48–16 count sequence,
the original gain returned without closing the stream. The factory
processor replay changed by at most 0.01 dB over the steady interval.
Both the pilot and a sufficiently strong program signal on its own
can coincide with the change. The [digital comparison](build-validation.md#comparing-both-music-renders-through-the-same-speaker-processor)
therefore ends before the point where this uncertainty matters.

Against the [rendered program and pilot](build-validation.md#comparing-the-gain-step-with-the-factory-model),
the median voltage response went from about −0.1 dB to −3.1 dB
relative to the predicted gain. A [client scan](build-validation.md#checking-the-windows-clients-of-the-codec)
found no static request for the Linux gain override at unmute.
In the [matching Windows callbacks](build-validation.md#amplifier-setup-and-repeated-enables)
the override stayed clear on both enables. Live Windows behavior
and the amplifier gain corresponding to each code remain unknown.

The [ASUS port replay](build-validation.md#speaker-compander-transport)
found a mismatch on the path carrying gain commands to both amplifiers.
With four one-bit channels, [per-channel packing](https://statics.cirrus.com/pubs/proDatasheet/CS42L42_DS1083F7.pdf#page=131)
and a gap of seven bits, the 32-slot payload model places left COMP
at slots 3, 11, 19 and 27 and right COMP at 4, 12, 20 and 28.
Of both packing modes and all 256 gap values, only per-channel
packing with 7 reproduced both sets. With zero gap, three of the four
positions on each side would be wrong. The register description
explains the SoundWire layout on another codec. It cannot establish
what either receiver sampled. [Reading both banks on Image74](build-validation.md#reading-both-timing-banks-on-the-pz13)
confirmed a zero second offset with per-channel packing on both
WSA8845s after prepare. With the aggregate change, all four fields
read back 7. The gain override and the boost port were left alone.
The [boost timing comparison](build-validation.md#boost-port-timing-in-the-windows-driver-and-linux)
found a second discrepancy. The model puts the second bit on each
side in a position also used for feedback. A [live read of both ports](build-validation.md#live-gain-and-soundwire-timing)
confirmed the mismatch while both feedback streams were active.
The receiver's interpretation of the second boost bit remains unknown.
Correcting the compander offset alone left the 3 dB step in place
with the gain override set. Neither amplifier changed its gain
register in the samples taken across that step.

On a different board, a [Surface Pro 11 trace](https://github.com/geocausa/SP11X1e-audio/blob/2c69ca02ced5f608a6c98db71a4be4307237209e/docs/findings/2026-08-15-WINDOWS-WSA-DRE-CTL1-LIFECYCLE-GAP.md)
found the gain override clear during Windows playback. A [follow-up
comparison](https://github.com/geocausa/SP11X1e-audio/blob/2c69ca02ced5f608a6c98db71a4be4307237209e/docs/findings/2026-08-17-DP2-OFFSETCTRL2-CSR-OFF-QUIET-CLOSURE.md)
reported strong broadband noise with the override cleared in Linux
and quiet output after programming the second COMP offset. That
experiment isolated the offset. Review 74 also requests the packing
field, as the ASUS routine does. Neither result establishes that DP2
explains the PZ13 level step with the override **set**. Do not clear
the override to test this on the installed speakers.

The [pilot ratio](build-validation.md#gain-changes-in-both-voltage-and-current)
changed by less than 0.58% across the step. A [separate
restart test](build-validation.md#thermal-state-across-speaker-restarts)
found that playback reset cleared the thermal reduction in emulation.
For [repeated 200 ms bursts](build-validation.md#repeated-bursts-with-one-simulated-hot-speaker)
this let 8–10 dB more signal through than the continuously running
hot control. The [Windows pause path](build-validation.md#windows-pause-and-speaker-graph-stop)
used a fade while leaving the shared speaker processor running.
In the [two-track replay](build-validation.md#switching-tracks-with-a-warm-speaker),
resetting just the sensor modules preserved the history. Stopping
the playback processor lost it at both modeled gain timings.
The final close still needs a way to handle a potentially hot restart.

**December 23, separate Android reference.** The WSA884x-specific
[calibration code](https://github.com/LineageOS/android_vendor_qcom_opensource_arpal-lx/blob/b068316f0c4ff45a0dfdd7757fd097fec127057d/device/Speaker/src/SpeakerProtectionwsa884x.cpp#L640-L658)
in the Qualcomm PAL mirror writes a resistance and calibration
temperature per speaker. Its [playback setup](https://github.com/LineageOS/android_vendor_qcom_opensource_arpal-lx/blob/b068316f0c4ff45a0dfdd7757fd097fec127057d/device/Speaker/src/SpeakerProtectionwsa884x.cpp#L1057-L1097)
uses the pair as a voltage/current reference. The
[request counter](https://github.com/LineageOS/android_vendor_qcom_opensource_arpal-lx/blob/b068316f0c4ff45a0dfdd7757fd097fec127057d/device/Speaker/src/SpeakerProtectionwsa884x.cpp#L1648-L1728)
keeps the shared sensing paths open for other clients and closes
them after the last request. The [idle timestamp](https://github.com/LineageOS/android_vendor_qcom_opensource_arpal-lx/blob/b068316f0c4ff45a0dfdd7757fd097fec127057d/device/Speaker/src/SpeakerProtection.cpp#L143-L182)
tracks last use. None of these operations restores a live thermal
gain or proves cooling. This is a comparison with another host
stack. It cannot establish how the ASUS Windows driver handles
the last close.

**December 21, offline.** The two-speaker model predicted the voltage
feedback from 12 quiet Linux tone measurements within **0.14 dB** in
the proposed channel order. Even the closest four-speaker assignment
missed by **1.23 dB** rounded to two decimals. This supports using
the stereo records for further software checks. There is no evidence
here for increasing the gain.

With both streams normalized to signed 16-bit full scale, divide the
modeled peak drive by the voltage feedback scale. For the first entry
this gives 13.740 / 21.80555 = 0.6301 feedback counts per PCM count.
The second entry gives 0.6272. The observed range was 0.6183–0.6243.
The table gives measured minus predicted level in dB, using the PCM
delivered to ALSA after any EQ.

| December 19 test | Left 800 Hz | Left 1,200 Hz | Right 800 Hz | Right 1,200 Hz |
| --- | ---: | ---: | ---: | ---: |
| [Direct](build-validation.md#december-19-2026-direct-stereo-boot) | −0.115 | −0.121 | −0.099 | −0.123 |
| [EQ, one side](#comparing-filtered-playback-with-amplifier-feedback) | −0.112 | −0.136 | −0.093 | −0.104 |
| [EQ, both sides](#simultaneous-stereo-through-the-speaker-eq) | −0.117 | −0.126 | −0.040 | −0.090 |

[Swapping the factory entries](build-validation.md#factory-gain-model-cross-check)
also kept every error within 0.17 dB. These data cannot resolve
factory channel order. The ratio combines the playback and sensing
gains, so errors in the two could cancel. All measurements came from
one diagnostic boot at low levels. They leave terminal voltage, clipping,
high-level compander behavior and physical shutdown unverified.

The [codec DMA replay](build-validation.md#codec-packing-and-the-minimum-usable-sensing-signal)
also rules out a factor-of-16 level difference from the two configured
packing branches. The four-bit shift compensates for the Q27 binary
point. Keep program volume upstream of the sensing tone. Reducing the
combined signal can leave the estimator without sufficient current
even when fresh samples arrive on time.

#### Per-speaker calibration and temperature errors

**December 19, [offline Hexagon tests](build-validation.md#december-19-2026-per-speaker-calibration-tests).**
The factory playback library reduced both channels by 12 dB when
either simulated speaker reached 100 °C with matching calibration.
Exchanging the two [Windows records](#windows-speaker-calibration)
could hide a hot left speaker. Simulating both sides hot at once
missed this error because the right estimate still triggered limiting.

Used the packed 8 kHz voltage/current path, normal mode and the ASUS
two-speaker profiles. Generated a 40 Hz voltage pilot at 204 counts
peak. Derived current using the scale ratio, trace resistance and
temperature coefficient inferred from `0x08001535`, assuming the
saved pairs follow left/right order. The resistive model used
`R0 × (1 + (T − T0) × 128 / 36994) + Rtrace`. Added DC offsets,
varying noise and an 800 Hz component. Fed both output channels an
independent 1 kHz signal at 1,000 counts peak. These are synthetic
inputs. Agreement with the same pairs used to generate the signals
checks internal consistency only.

Stepped **one** modeled side through 25, 70, 90 and 100 °C for 1.5 s
each while holding the other at 25 °C. Each temperature column below
comes from a separate run with that side hot. Compared the last
100 ms at 100 °C with the last 100 ms at 25 °C. Both output channels
changed by the same amount in each run.

| Input | Left estimate | Right estimate | Output change, left hot / right hot |
| --- | ---: | ---: | ---: |
| Saved pairs in registry order | 99.66 °C | 100.74 °C | −12.00 / −12.00 dB |
| Backup selected on both | 78.59 °C | 75.07 °C | 0 / 0 dB |
| Saved pairs exchanged | 78.65 °C | 123.21 °C | 0 / −12.00 dB |
| Hot side's pilot held at 25 °C | 24.75 °C | 25.62 °C | 0 / 0 dB |
| Hot side's pilot current multiplied by 1.05, integer truncation | 84.51 °C | 85.43 °C | 0 / 0 dB |
| Hot side's pilot current removed | Invalid | Invalid | 0 / 0 dB |

In the last three tests the change began after the first 1.5 s.
Noise and the 800 Hz component continued. The held and rescaled
pilots still yielded valid flags in every final window. Removing
both pilot components on that side also gave invalid estimates
with no additional limiting. A changing stream and a valid flag
alone cannot establish that the pilot tracks the load.

**Missing calibration.** With both sides stepping together and the
calibrated mode selected, omitting the inner calibration setter and
sending two zero pairs gave identical results over all 6,000 frames.
Both estimates read 289.02 °C with valid flags in all four sampled
windows. The left output was already down about 12 dB at 25 °C.
Zeroing either pair alone gave that reading only on the affected side.
With backup selected on both, omitting the setter matched supplying
both saved pairs byte for byte. Reordering the two inner setters
with valid pairs also matched the calibrated control. This tests
library behavior with a fresh instance. It does not establish which
packets a running OS submits. Reject missing or partial pairs before
[setting up the graph](#calibration-setup-and-feedback-monitoring).

**Independent check on order.** Reused the four [physical tone
measurements](#feedback-transport-on-vitop1219) with TOP_CFG1 set to
3 and active Offset2 zero. Replaced only the DC coil resistance in
the factory impedance model with each temperature-adjusted saved
value. At 25 °C the RMS complex impedance error was 0.61 Ω in
registry order and 0.80 Ω reversed. The right side drove most of
the difference. Left at 800 Hz alone favored the reverse order.
Registry order won at all 351 common temperatures from 10 to 45 °C
in 0.1 °C steps, including all four combinations of ±3% magnitude
scaling per side. Scaling left up 4% and right down 4% reversed
the ranking throughout. These are sensitivity tests. The physical
scale error is unknown. Verify each side against an independent
electrical reference at a known temperature before using the pairs.

#### Can the feedback establish coil temperature?

**December 20, offline only.** In the [resistive pilot model](#per-speaker-calibration-and-temperature-errors),
an overread of current by **2.95% left or 2.87% right** makes a 100 °C
load produce the same voltage/current ratio as a 90 °C load. This
calculation assumes the saved pairs in registry order. It describes
an ambiguity in the input to the estimator. It does not measure
sensor error or establish a safe temperature.

Write total resistance as `s × (C + T)` with slope `s = R0 × α`
and `C = (R0 + Rtrace) / s − T0`. With voltage unchanged, the
current multiplier that hides this difference is
`(C + 100) / (C + 90)`. The two hypotheses produced identical
rounded pilot samples. A known cold reference cancels a fixed
multiplicative scale error in the ratio of hot to cold resistance.
If the reference is 25 ±2 °C and that ratio can drift by ±3%,
a nominal 100 °C result is compatible with approximately 87–114 °C,
even before accounting for noise and model error.

**December 21, offline.** With the saved pairs in registry order,
a 3% current overread puts a simulated 100 °C load at an apparent
89.82 or 89.57 °C. Both fall below the 90 °C comparison point.
Allowing ±3% uncertainty in the [burst calculation](build-validation.md#tracking-restarts-in-the-pilot)
withheld every one of these misleading classifications. It also
withheld every nominal 100 °C result. A simulated current that
continued to follow the audio at the 25 °C ratio still appeared
cool throughout. Neither the existence of the pilot nor its agreement
with a known test tone proves that the current tracks actual heating.

The [800 and 1,200 Hz observations](#feedback-transport-on-vitop1219)
do not supply that reference. Holding the factory reactive components
fixed and fitting only the real coil resistance gave temperatures
that differed by 8.0 °C on the left and 12.7 °C on the right between
frequencies. Imaginary impedance errors of 0.14–0.76 Ω remained.
These fits are a consistency check. Neither is a thermometer reading.

**An independent check on the pilot.** Replaying the synthetic
inputs from the single-speaker trials with the matching saved
calibration reproduced the 100 °C load within 1 °C in the final
1.5 seconds even when the emulated DSP had used swapped or backup
records. The same check accepted a frozen 25 °C pilot as cool.
An error shared by the two estimators can escape both.

In a [two-frequency simulation](build-validation.md#thermal-estimate-cross-checks)
the 40 Hz and higher-frequency estimates disagreed by at least
56.66 °C when only the pilot stayed cold during a 25 to 100 °C
change. Healthy trials differed by up to 18.61 °C. When the current
reading increased by 5% at **both** frequencies, both estimates
fell below 90 °C in 318 of 320 trials. Inferring a gain correction
from the two frequencies introduced 116 misses in 320 healthy
trials at the lower simulated drive levels. Do not apply that
correction or use agreement as permission to raise gain.

**Stopping from the raw pilot.** A [private Linux reader replay](build-validation.md#stopping-on-a-hot-simulated-pilot)
requested Stop after 100 ms in all 32 nominal 100 °C cases,
without consulting the DSP temperature estimate. A 3% current
overread hid every one of those cases. Allowing for that error
also stopped all 32 trials at 80 °C. Holding the pilot at a
cold ratio while continuing to vary the noise escaped detection.

Checking pilot consistency across two halves of a window improved
availability during simulated speech and music. At the lowest
level both DJ excerpts still lacked a usable measurement in every
window. Applying the continuous-pilot test to ordinary playback
would interrupt healthy audio. Ignoring inconclusive windows
would leave periods with no independent thermal check.

The next electrical check needs independent measurements of
terminal voltage, current and cold resistance at a known temperature
for each side. Compare the sensed ratios and phase against that
reference at more than one level. The remaining uncertainty includes
drift with temperature and load. No physical heating, travel or
power limit was tested.

#### What the amplifier trim can establish

**December 20, offline.** The Windows codec's [operation table](#active-soundwire-and-dsp-conversion-on-vi1219)
selects the routine at RVA `0x32be0`. Operation zero requests setup.
Selectors 1 through 7 converge before the two trim calls. The
selector comes from the smaller of a configuration word and a
byte supplied to a register read. An unsupported selector can
skip these calls. The register helper at `0x30f58` also has a path
that can return success without submitting a bus request.

| Field | Windows setup request | Linux initialization |
| --- | --- | --- |
| Current sense resistance trim, `0x38a8` bits 5–2 | 8 | 8 |
| Boost current limit trim, `0x38a6` bits 2–0 | 0 | 0 |
| Boost configuration selector, `0x38a6` bit 3 | 1 | 0 |

The two Windows calls at `0x330e0` and `0x330f4` use constant
bytes. The [related Android driver](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L100-L151)
updates the two trim fields by mask, preserving the boost selector.
The [Linux codec](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/wsa884x.c)
uses whole bytes in its initialization table. The boost bit's
effect on this board remains unknown. Do not copy it.

The speaker's current limit also changes during startup. The
Linux request at `0x3091` changes from `0x24` to `0xd4` with
PBR off or `0x54` with PBR on. Windows has a `0xd4` request
at `0x33254` and a later conditional `0x44` at `0x333d8`. The
[saved internal-boost setting](#windows-speaker-gain-and-boost-requests)
selects that second call after successful setup.
The [initialization comparison](build-validation.md#amplifier-setup-and-mute-errors)
cannot establish which state was active during calibration.

The fixed trim supplies no independent measurement of current.
Compare a cold voltage/current ratio to the actual reference
used for that speaker, accounting for trace resistance and the
temperature difference from calibration. A repeatable change
after resume at the same temperature could expose a scale step.
Agreement at one temperature still leaves drift under load open.
The [saved Windows pairs](#windows-speaker-calibration) alone
cannot resolve this.

#### Calibration events and stale results

**December 19, [offline DSP and host tests](build-validation.md#december-19-2026-calibration-event-replay).**
The factory VI module preserved the order of the two packed input
words in calibration mode. The first result followed the first word,
including when the simulated loads traded places. A success event
could still arrive after a loss of feedback near the end of calibration.

Used mode 1 with quick calibration off, the two-speaker ASUS profiles
and the [packed voltage/current order](#feedback-transport-on-vitop1219).
Generated a 40 Hz sinusoid at 1,000 peak voltage counts and calculated
current from each channel's scale ratio, trace resistance and an
ideal resistor. Each run started with a new instance. Captured the
per-speaker event `0x08001511` and compared it with the inner library
result `0x123456a4` at each callback. The wrapper takes the low four
bits of each state and retains its Q24 resistance.

| Simulated loads, first / second | Result, first / second | Estimated Ω, first / second |
| --- | --- | --- |
| 7 Ω / 8 Ω | Success / success | 6.944 / 7.934 |
| 8 Ω / 7 Ω | Success / success | 7.935 / 6.941 |
| Missing / 8 Ω | Timeout / success | — / 7.934 |
| 7 Ω / missing | Success / timeout | 6.944 / — |
| 5 Ω / 5 Ω | Success / failure | 4.959 / 4.958 |
| 13 Ω / 13 Ω | Failure / failure | 12.894 / 12.893 |

The 5 Ω difference followed the per-side **typical coil resistance**
and calibration range factor. In separate copies of `0x08001535`,
setting the first typical value to 8 Ω made both fail. Setting the
second to 7 Ω made both pass. Changing only the first range factor
from 1.5 to 1.25 made both fail. Changing only the second to 1.75 made
both pass. Editing the backup resistance to 7 or 8 Ω on either side
alone left the original split unchanged. These simulated decisions
are unsuitable as physical operating limits.

The installed Windows `qcadcm8380.sys` checks the states at RVAs
`0x83f5c–0x83fa4`. On its successful cache update path
`0x84080–0x840cc` it copies resistance at event byte `8 + 8i` to
cache byte `0x4c + 4i`. The client callback preparation at
`0x840e8–0x84120` preserves index `i`. The [registry read](#calibration-setup-and-feedback-monitoring)
also preserves index order. These checks leave the intervening
physical scale unverified. The [miniport copy and writer](#how-windows-pairs-resistance-and-temperature)
also preserve the indices on the successful path. The Windows capture
does not show the original calibration in progress.

**Loss near completion.** With uninterrupted inputs the inner result
changed to success at 2,100 ms. The first successful callback arrived
at 2,114 ms and repeated every 15 ms through 2,489 ms. Zeroing both
signals on one side for the final 50, 100 or 150 ms of the 2,100 ms
interval and leaving them zero still produced two successes. At 200
or 250 ms of loss the affected side timed out. Tested each side
separately. Reversing current polarity on one side also passed.
The callback cannot certify feedback continuity or polarity.

**Linux replay.** Replaying a completed event immediately after
rearming the earlier [private candidate](#calibration-setup-and-feedback-monitoring)
populated its new calibration cache with the old pair. A revised
candidate assigns a nonzero registration token per attempt, rejects
overlapping attempts and requires each input to report warmup and
then progress before accepting success. The host tests rejected old
and zero tokens, skipped progress and reordered states. Of 64 replayed
sequences, 30 produced two success states and entered the normal-mode
packet in order. The other 34 left the cache unavailable. The 30
include the undetected late losses above. The additional checks
address replay only.

The emulated module copied a test token from its registration slot
to the client callback. The actual graph transport still has to
return that token to Linux. Independently verify continuous feedback
through the last measurement and check both loads electrically
before accepting a new calibration on hardware. No tablet calibration
was run or saved.

#### Checking calibration against raw feedback

**December 19, [offline tests](build-validation.md#december-19-2026-feedback-monitor-replay).**
The emulated VI module reported successful calibration on **both**
speakers in 16 trials with damaged feedback. Replaced the last 50 ms
of the measurement on one input at a time with zero, a small varying
signal around a DC offset, a constant, or samples from 120 ms earlier.
The module's optional output preserved every substitution. This gives
an independent way to check the input before storing the result.

Used the [output split parameter](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1456-L1483)
(`0x080011c2`). With zero, the output contained two planes of packed
32-bit voltage/current pairs. With one, it contained four signed
16-bit planes in V1, I1, V2, I2 order. Checked 84 packed runs and
repeated 12 with split output. The two formats agreed sample for
sample and gave identical event histories in those repeats.

The private Linux prototype now holds a successful pair until the
same run supplies 18 consecutive 960-frame blocks at 8 kHz. It skips
the first 100 ms, scores 80 cycles at 40 Hz and stops at frame 16,800
exclusive, halfway through the last block. The first success at
2,114 ms can precede the last block at 2,160 ms. Neither the cache
nor the channel status exposes success while waiting. An abort,
conflicting result or rejected block prevents publication.

The bench thresholds require at least 32 counts peak, at least 90%
of AC energy at the pilot frequency and a positive voltage/current
dot product on each side. Per input, power must stay within 6% of
the first measured cycle and the complex amplitude within 25% of
that initial magnitude in the complex plane. A sample at either
signed limit fails the measurement. These choices target synthetic
resistive loads and have no established tolerance on real speakers.

Of 84 distinct cases, 50 produced paired DSP success. The prototype
accepted 12 and withheld 38, including all 16 substitutions, the
50–150 ms losses on each side and single current reversals. The
other 34 stayed unavailable. Outcomes agreed for four delivery
schedules and for the 12 split repeats. The accepted cases included
a steady 5% current scale error from startup, swapped simulated loads
and loss starting just after the measured interval. A replay displaced
by one exact 25 ms cycle also passed a host test. The pilot alone
cannot prove freshness, scale or physical channel identity.

**Normal playback.** Repeated the [paired VI and playback tests](#from-voltage-and-current-faults-to-playback)
with no monitor, packed output and split output. Across 17 scenarios,
the generated stereo audio, thermal records, excursion records and
recorded fault indicators matched byte for byte across all three
configurations. Both outputs preserved every input sample, including
when one lane looped a previous 120 ms block while the VI library
reported valid thermal data. A separate reader could check for those
repeats. This test supplied a fresh output buffer every millisecond.
It does not show what happens if the reader stalls on the device.

**Integration gap.** Expanding the [two-speaker reference topology](https://github.com/Srinivas-Kandagatla/audioreach-topology/blob/b94d118dff5f334b8633338268ccf148a482b1d2/audioreach/subgraph-device-codec-sp-vi-dma-capture-2spkr.m4)
for the Mahua example produced a VI output port with destination
instance zero. The DSP control link to playback supplies no Linux
sample reader. The reviewed driver also selects one shared-memory
endpoint per graph open and stores a single data mapping handle per
graph ID. The existing PZ13 bypass capture uses a separate graph.

#### Linux feedback monitor prototype

**December 19, offline only.** There is room for a read endpoint
on the speaker backend in the two-speaker example. Playback writes
to frontend graph 1. Backend graph 105 has no playback shared-memory
endpoint of its own. The private [topology test](build-validation.md#december-19-2026-linux-feedback-monitor-prototype)
connected VI instance `0x6191` output 1 to read endpoint `0x6194`
input 2 in the same container. The graph builder preserved the
control link to playback protection instance `0x6052`. No user
capture device or tuning from the example laptop was needed to
serialize the graph.

The prototype sends four reads to the new endpoint and reuses each
buffer with a fresh request token, up to 18 reads per attempt. Each
7,680-byte reply must cover 120 ms of packed feedback. It checks
the address, mapping, status, size, source and destination ports,
request order and timestamp before checking the pilot. It also
rejects an exact repeat of any individual voltage or current lane
from the previous four periods. A valid DSP report and all required
samples must belong to the same attempt. In the host test, a
missing final report expired at 360 ms after the last block.
Repeated success reports after completion left the result unchanged.

**Timing remains unverified.** The [AudioReach reference implementation](https://github.com/AudioReach/audioreach-engine/blob/d416046c2acc858400adcc605b86954c63c34cae/fwk/spf/containers/gen_cntr/ext/rd_sh_mem_ep/src/gen_cntr_rd_sh_mem_ep.c#L696-L735)
copies the output timestamp and its validity flag. It clears the
flag when byte count or frame count is zero. The host supplied
the time of frame zero and advanced timestamps by exactly 120,000
microseconds. The [PZ13 bypass test](#feedback-driver-on-vicheck1219)
confirmed a 56-byte reply but left the timestamp fields undecoded.
Neither clock alignment with the pilot nor timestamp validity on
the VI path has been measured.

Before testing calibration, verify backend graph acceptance, the
four physical input slots and the timestamp fields with a passive
monitor. The offline reader cannot authorize speaker calibration or
a gain increase.

#### Where the feedback timestamp comes from

**December 20, offline.** The PZ13 feedback module left the output
timestamp and its validity flag unchanged across [15,000 emulated
calls](build-validation.md#feedback-timestamp-tests). A valid input
time alone did not fill a blank output descriptor. When the test
provided an output time 750 µs earlier than the input, the module
preserved that difference. The offset was a test value.

The [AudioReach processing loop](https://github.com/AudioReach/audioreach-engine/blob/d416046c2acc858400adcc605b86954c63c34cae/fwk/spf/containers/cmn/topologies/gen_topo/core/src/gen_topo_data_process_island.c#L1637-L1642)
selects input timing when the module has one input port and permits
only one. For an [empty output buffer](https://github.com/AudioReach/audioreach-engine/blob/d416046c2acc858400adcc605b86954c63c34cae/fwk/spf/containers/cmn/topologies/gen_topo/core/src/gen_topo_data_process_island.c#L1772-L1792)
it subtracts the declared algorithm delay and copies the validity flag
before calling the module. Our test graph has one incoming connection
and a maximum of one input port on VI. The two packed speaker channels
share that port. This is a possible source of timestamps. The installed
framework and its delay settings remain unverified.

The vi201220 driver logs size and status but does not expose these
timestamp fields. Its GLINK trace records transport sizes and timing.
A private observer for that driver counts valid and unusable 56-byte
headers, other lengths, exact 20 ms steps, repeated or backward times
and other forward steps. It only counts accepted blocks and reports
totals at close. A gap breaks the interval comparison. It does not
store audio or log absolute timestamps.

The observer has only run offline. Even a perfect sequence on
the 20 ms bypass path would leave the calibration pilot origin and
timing on the separate 120 ms monitor path unresolved.

#### Which sample the DSP reports

**December 20, offline.** The [emulated PZ13 firmware](build-validation.md#speaker-feedback-reply-replay)
copied the first frame's time and validity into the output buffer
when its frame count was zero. Later frames with different times and
flags left those fields unchanged. The response writer returned the
14-word [AudioReach V2 layout](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/rd_sh_mem_ep_api.h#L353-L435)
for requests without inline metadata. Counting bytes from the start
of the payload, the signed microsecond time occupies bytes 20–27.
Bit 31 of the word at byte 28 indicates validity. The frame count
starts at byte 32. Zero frames or zero data bytes cleared validity.
The extra offset word in the pinned Linux declaration would shift
all three fields.

The private reader rejected a first block 20 ms early when the test
provided an independent start time. Giving the reader the first
reply's time as its reference let the entire displaced sequence pass
in all 12 trials. The reader can check continuity, but it still needs
a separate reference for the first sample. Before connecting it to
playback, establish which clock supplies the input frame, how it
relates to speaker output and how much delay the graph adds. Leave
calibration and the playback gate disconnected until then.

#### Codec interrupt time and Linux delivery

**December 20, offline.** The [splitter renderer](https://github.com/AudioReach/audioreach-engine/blob/d416046c2acc858400adcc605b86954c63c34cae/fwk/spf/modules/spr/api/spr_api.h#L345-L441)
can pair session time with estimated hardware time when AV sync is
enabled. Of 45 factory subgraphs with renderer settings in the tables
examined, 26 enabled AV sync and 19 disabled it. The speaker backend,
the reference playback frontend and the private graph 105 backend
lacked that renderer. The codec DMA getter also rejected the session
time query. These records cannot establish which path Windows uses.

The codec DMA getter did supply the [interrupt time interface](https://github.com/AudioReach/audioreach-engine/blob/d416046c2acc858400adcc605b86954c63c34cae/fwk/spf/interfaces/module/capi/capi_fwk_extns_signal_triggered_module.h#L128-L184).
Its 12 bytes hold three DSP-local pointers to a time latch, an update
function and its context. Linux cannot read a timestamp from that
handle. On the emulated fixed-clock path, 19,200,000 ticks became
one second. At 8 kHz with a factor of two, two extra fill units
changed the time by 125 µs. Direction reversed the signs of both
the fill and delay corrections. The running clock selection and its
offset from the ARM counter remain unknown.

When either the tick or fill read failed, the update function
returned an error and replaced the previous time with zero. In all
four injected failures the trigger handler still marked the latch
valid and the capture frame carried its timestamp flag. Processing
returned an error. A later stage could discard that frame before
Linux sees it. The flag alone cannot prove freshness, and zero can
also be a legitimate session time.

The [passive diagnostic](build-validation.md#codec-trigger-and-host-counter-replay)
compared ARM callback entry with the first frame's timestamp under
a simulated shared clock. A block stamped 20 ms early and a block
delivered 20 ms late both gave 42–43 ms, against 22–23 ms normally.

#### Separating Linux delivery time from feedback age

**December 20, offline.** GLINK finishes assembling a message before
calling the packet router. The router copies the packet and schedules
a single receive worker, which calls the speaker driver. The private
[20 ms diagnostic](build-validation.md#speaker-packet-arrival-tests)
now reads the ARM virtual counter at router entry, before allocation,
and again at driver entry, before the graph mutex. The first reading
travels with the packet in Linux memory. Neither the wire format nor
the watchdog uses it.

The interval between these two reads covers copying, waiting for
the worker and dispatch. It can be measured even if the DSP clock
origin is unknown. The first column of measurements below assumes
the DSP and ARM clocks share an origin, as they did in this replay.

| Simulated condition | First frame to router (ms) | Router to driver (ms) | First frame to driver (ms) |
| --- | ---: | ---: | ---: |
| Reference | 22 | 0–1 | 22–23 |
| Timestamp 20 ms early | 42 | 0–1 | 42–43 |
| Linux dispatch 20 ms late | 22 | 20–21 | 42–43 |
| Delivery to router 20 ms late | 42 | 0–1 | 42–43 |
| Dispatch two packets together | 22 | 0 and 20 | 22 and 42 |

The extra reading isolated delay inside Linux after reassembly.
Time spent in firmware, transport, fragment assembly or interrupt
handling before router entry still looks like an older sample.
The diagnostic summarizes accepted replies only. A gap that already
tripped the timeout will be absent from its range. Never deduct the
dispatch time from the watchdog deadline. Late feedback is still
late when the speaker driver gets it.

#### Feedback timestamps on virx1220

**December 20, one watched boot, digital silence.** The
[instrumented kernel](build-validation.md#virx1220-kernel-and-silent-test)
accepted 250 consecutive 1,280-byte replies over five seconds on
the private converter bypass. Each carried a nonzero, valid timestamp
and a count of 20 frames. All 249 timestamp differences were exactly
20,000 µs. All 250 timestamps paired with the ARM counter within the
observer's ±1 s reporting window.

| Interval (µs) | First block | Minimum | Maximum |
| --- | ---: | ---: | ---: |
| Router receipt minus DSP first-frame time | 20,181 | 20,108 | 20,293 |
| Linux router entry to driver entry | 308 | 5 | 429 |
| Driver entry minus DSP first-frame time | 20,490 | 20,113 | 20,540 |

The observer rounds counter values and elapsed ticks down separately.
This accounts for the 1 µs difference in the first row sum. Extrema
can come from different blocks. Linux dispatch accounted for under
0.43 ms in every accepted block. The first comparison is consistent
with one 20 ms block plus 108–293 µs, assuming a common time origin.
It cannot separate fixed clock offset from transport or graph delay.

The first userspace read took 21.209 ms. Subsequent intervals were
18.837–21.414 ms, median 20.060 ms and mean 20.002 ms. The reader
consumed 39,999 sample frames. In 249 complete blocks, none of the
four inputs repeated a previous block within a two-count span of
differences over the preceding 24 blocks. The smallest spans in
left voltage, left current, right voltage and right current order
were 7, 8, 7 and 8 counts.

Silence provides no independent playback edge. The [driven run](#four-pulses-on-virx1220)
below compared playback completion with voltage and current
transitions on the same boot. Absolute timing on the protection
graph, the 120 ms calibration path and physical shutdown remain open.

#### First feedback relative to the capture command

**December 20, virx1220 on battery, digital silence.** The
[five-second timing check](build-validation.md#capture-start-on-virx1220)
put the reported first sample roughly **1.2 to 2.0 ms** after the
probable backend Start transmission event. The probable reply was
1.675 ms after that event, inside this interval. The timing cannot
tell us which side of the reply the sample belongs to. Using either
the send or the acknowledgment as the exact sample time would be
unjustified.

The Linux transport records the incoming message before delivering
it to the packet router. The driver reads its counter before calling
the completion handler that queues a replacement buffer. Subtracting
the reported sample age at those two points gives lower and upper
bounds, conditional on the packet identification and clocks. The
trace recorded message timing and lengths. It did not establish the
opcode, a shared time origin or the physical sampling instant.

The result is compatible with the [startup window](#bounding-the-first-feedback-timestamp)
on this bypass boot. It leaves the independent reference for graph
105 unresolved. All 250 readings advanced normally with the
experimental watchdog off.

#### Checking speaker feedback age before sending audio

**December 20, offline.** A feedback stream can arrive at the right
rate while every sample is one block old. In the [driver replay](build-validation.md#speaker-sample-age-replay)
the earlier prototype released application audio in all 56 starts
where the supplied origin and DSP timestamps were both 20 ms early.
After an idle gap it also released more audio in 168 trials where
the first sample was already 40 ms old at the attempted write.

The private candidate now checks the first sample against the ARM
counter at router receipt, in the driver and before each application
write. The experiment assumes a shared clock origin and a 19.2 MHz
counter. It expects 20 one-millisecond frames and accepts sample ages
from 20 ms up to, but excluding, 40 ms. A bad reply stops the stream.
If a valid block expires while the sender waits, the sender holds the
audio for fresh feedback. The 120 ms calibration path is separate.

The revised checks blocked all these cases. They cannot tell when the
payload was measured if a new timestamp accompanies an old reading.
With current headers, the existing history caught exact copies from
20 and 480 ms earlier. All 168 copies from 500 ms earlier passed.
This is a simulated limit of the 24-block history. There is no
evidence here that the PZ13 actually retimestamps old readings.

The [bypass measurements](#feedback-timestamps-on-virx1220) motivate
the test interval. The combined graph still needs its own clock and
delay measurements and a source for the independent start time. No
timing check here verifies that the DSP limiter uses new readings.

#### Bounding the first feedback timestamp

**December 20, offline.** A block can pass the age check even when
its reported first frame predates the command that starts capture.
For example, a frame dated 10 ms before Start appears 30 ms old
when the reply arrives 20 ms after Start. If the supplied clock
reference has the same error, both checks pass.

The private prototype now reads the ARM counter immediately before
sending the exclusive backend Start command. It clears this reading
for each new reader. For the first normal reply it requires the
reported time to fall between submission and router receipt minus
20 ms, inclusive. It rejects a missing start time and a total
interval below 20 ms or at least 40 ms. The separate 120 ms
calibration path is unchanged.

In the [startup replay](build-validation.md#speaker-start-timestamp-replay),
recording the time before transaction setup missed a simulated
7 ms wait. Moving the read to the send call caught it. This assumes
a fresh backend, a full block of new data and a common clock origin.
The interval cannot identify the exact first sample or detect old
data given a plausible new time. The prototype still requires an
independent timestamp. That test fixture supplied it in advance,
before queuing reads.

#### Reading the first frame time after Start

**December 20, offline.** The previous interface required the time
of a future event. The revised private reader checks a capture
sequence number before queuing any reads. On the first well-formed
reply it asks the same source for the sequence number and the first
frame time together. It requires exactly one new start, checks that
time against the [submission interval](#bounding-the-first-feedback-timestamp)
and requires exact agreement with the packet. The source gets the
device only. It must return a coherent reading without waiting for
the packet router. The 120 ms calibration path is unchanged.

The [driver replay](build-validation.md#speaker-clock-source-replay)
generated the reference at simulated capture start. A frozen or
skipped sequence stopped playback even with the correct time. A
1 µs difference also stopped it. A suitable source needs to supply
the **sample time**, including the buffering correction. A raw
interrupt time alone would cause false stops.

In the [emulated codec](build-validation.md#speaker-clock-source-replay),
the fixed-clock path at 8 kHz with factor two first truncated the
19.2 MHz tick conversion to microseconds. It separately truncated
the fill correction, then applied the direction and delay. One
fill unit shifted the timestamp by 62 µs, two by 125 µs. Combining
the divisions and rounding down once gave a 1 µs discrepancy in
3,072 of 13,824 comparisons.

The emulator used synthetic register reads. The [codec interrupt
interface](#codec-interrupt-time-and-linux-delivery) provides DSP-local
pointers. The timestamp propagation parameter `0x08001a7e` did not
provide a separate clock either. Both get and set returned 4 in
the codec replay. No independent sequence and time source has been
verified on the tablet. The private reader remains disconnected.

#### Can a second capture endpoint verify the clock?

**December 20, offline.** The AudioReach [push position buffer](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sh_mem_pull_push_mode_api.h#L234-L311)
exposes a counter, a byte index and a time in microseconds. In the
[emulated PZ13 push routine](build-validation.md#push-position-replay),
an input marked valid supplied that time directly, even when zero.
With validity clear, the routine read the DSP counter and converted
it to microseconds. The published record did not identify the source.
When the two times agreed, all 250 records matched across two
synthetic runs. This shows an ambiguity in the interface. It does
not establish that the PZ13 substitutes timestamps in normal use.

The index advanced by the bytes copied. One 20 ms input and two
successive 10 ms inputs ended at the same index, but the latter
reported the second input's time, 10 ms later. Even an empty input
advanced the counter. Readers need a stable nonzero counter around
the read for consistency. That counter cannot establish a new
capture session or prove that new samples arrived.

Keep the [read endpoint's first-frame validity](#which-sample-the-dsp-reports)
in the diagnostic. Adding a push branch would give another view of
the supplied time and could conceal a missing timestamp. It cannot
provide the independent reference required by the prototype.

#### Playback timing and battery queries on virx1220

**December 20, same diagnostic boot on battery.** Two attempts to
measure a four-pulse sequence stopped in the userspace sampler.
The kernel accepted 62 and 82 consecutive feedback blocks, with
exact 20 ms timestamp increments and no reported failure. In the
first attempt the reader saw excess data but did not report the
count. In the second, 320 frames were ready after 80 reads. The
sampler expected 160 or 161. The DSP timestamps and Linux router
receipts remained regular. Neither attempt measured a complete pulse.

The second attempt had written 231 playback periods. ALSA had
reported 224 complete. Period 230, counting from zero, was the
first 10 ms of the first pulse. Queuing that period does not
establish that the left speaker emitted it.

The test itself read the power source synchronously before writing
the first tone period. In a separate read-only check, the first USB
power query took 46.594 ms. Reading all three power properties and
the watchdog switch took 48.15 ms in total. The next five sets took
3.904–5.174 ms. The [timing replay](build-validation.md#power-checks-during-pulse-timing)
reproduced the exact counters with a 48.15 ms wait. The interrupted
attempts did not time the queries, so this remains a plausible cause.
The revised sampler runs the power check on the same worker used
for register reads and requires a completed result before each pulse.

#### Four pulses on virx1220

**December 20, on battery, diagnostic bypass.** The corrected check
completed once at the account chooser. The first pre-pulse power
check took 47.814 ms on the worker. All 250 feedback blocks arrived
individually. The DSP timestamps advanced by exactly 20 ms on all
249 transitions. Router receipt followed the reported sample time
by 20.083–20.248 ms. Dispatch took another 4–133 µs.

Direct stereo playback used one 240 ms pulse per row, with 10 ms
ramps and 96 peak counts. V and I are median peak amplitudes in
raw counts. Phase is voltage relative to current. Delays cover both
half-height crossings of both readings against playback completion.

| Speaker | Hz | V | I | Phase | Edge delay (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Left | 800 | 59.64 | 45.15 | −11.32° | 7.455–8.022 |
| Right | 1,200 | 59.58 | 48.08 | −3.24° | 7.414–7.912 |
| Left | 1,200 | 59.69 | 49.31 | −3.55° | 7.271–7.564 |
| Right | 800 | 59.50 | 43.77 | −10.72° | 7.575–8.000 |

Across 16 edges the median electrical delay was **7.569 ms**.
The widest poll interval at an edge was 0.579 ms. Elsewhere one
playback poll spanned 78.796 ms. The largest opposite-side response
at the requested pitch was 0.80 count. The smallest separation
between corresponding driven and undriven readings was 35.57 dB,
rounded down. Compared with [earlier direct stereo](#native-stereo-eq-and-diagnostic-playback),
all eight amplitudes agreed within 0.068 dB and all four phases
within 0.35°. No input matched a prior block within the two-count
span over the 24-block history, including 19 steady blocks per input.

The [older four-slot run](#matching-quiet-pulses-to-feedback-on-viwatch1219-stall)
gave a median of 6.465 ms. The boots, format and period lengths
differ, so the 1.104 ms difference cannot be attributed to one
change. The measured delays describe the relationship between
two ALSA streams. They do not measure acoustic latency or establish
a clock origin for protected playback. The [watchdog replay](build-validation.md#replaying-the-virx1220-pulses)
used these results offline. The tablet watchdog stayed off.

#### Testing for a single repeated feedback block

**December 20, simulation only.** A repeating tone can give a
plausible answer to the wrong question. An entire sequence delayed
by 20 ms failed the [pitch test](build-validation.md#varying-the-feedback-test-pitch)
in all 128 trials. When just one 20 ms block repeated, the test
missed **212 of 1,152** substitutions. In those cases the old block
contained the pitches expected at the new position.

The revised experiment uses each pattern once and excludes matching
adjacent pitch pairs at either alignment. It also checks the final
burst separately because only one scoring window falls in the last
block. This left 646 of 12,870 balanced patterns. The simulation
detected all 1,152 substitutions in the revised set and all 30,720
interior substitutions at varied offsets.

The test still accepted every response delayed by an extra 3.25 ms.
Reusing a pattern allowed its old response to pass. A pitch match
cannot establish the exact sample time, electrical scale, continued
feedback between tests or operation of the DSP limiter. The modeled
response omits ringing and the protection graph's pilot. This is a
way to look for faults offline. It does not authorize speaker output.

#### Short stereo pattern on virx1220

**December 20, on battery, diagnostic bypass.** Each speaker played
sixteen 10 ms bursts in one 160 ms sequence. The pitches were
800 and 1,200 Hz, with the opposite pitch on the other side. Each
of the four voltage and current readings matched all 16 expected
pitches. None of the 64 windows was weak. Each input also failed
when scored against the other speaker's pattern.

After Stop, replacing one aligned 20 ms block with its predecessor
in a RAM copy failed the test in all 32 trials. The physical
feedback remained connected. This [one run](build-validation.md#short-stereo-pattern-rehearsal)
confirms that the readings tracked their respective speakers during
the pattern. It cannot establish continuous freshness or operation
of the limiter. The kernel watchdog was off.

#### Where the pitch test loses visibility

**December 20, firmware emulation.** In the [paired DSP replay](build-validation.md#repeating-feedback-before-and-after-processing)
we repeated one 20 ms interval at two points in the signal path.

| Location of repeat | What changed |
| --- | --- |
| One input to the voltage and current processor | The pitch check identified the affected input in all eight cases. Playback continued unchanged during the repeat. |
| Both control records entering the playback processor | All 20 thermal and all 20 excursion records contained stale values. Every output sample and every monitor reading matched the fresh run at both widths. |

Even a completely disconnected control link gave the same audio
and readings as a working link in the cool runs. With a modeled
100 °C load, the connected processor reduced the pitch components
below the test threshold. The disconnected one passed the pitch
test. Treat weak responses as inconclusive. Raising the drive until
the test passes could work against the limiter.

Keep the sensor check separate from validation of the control link.
The [muted resistance test](#checking-both-feedback-paths-with-zero-playback)
can test routing at the receiver, but sparse reports can miss skipped
updates. Neither check establishes a safe operating level.

#### Stereo watchdog stops on virx1220

**December 20, battery, one test per side.** Both amplifiers reported
stopped in each test. The watchdog received a simulated loss signal
on playback completion 285 while physical feedback remained connected.
This tests the response to a stop decision. It does not establish how
quickly a real fault would be recognized.

Used the [fixed pattern](build-validation.md#stereo-watchdog-stop-rehearsal)
at 96 peak counts, 48 kHz stereo, 10 ms writes and 20 ms feedback.
The selected side played an 80 ms reference at 1,200 Hz followed by
an 800 Hz test tone. All 291 writes matched the driver counts of 76
muted and 215 checked periods. Six writes remained outstanding at
the trigger, including 30 ms of a second 1,200 Hz tone. No microphone
was used, so the audibility of the queued tone is unknown.

| Driven side | Loss log to watchdog trip | Loss log to DSP stop reply | First stopped reads, left / right |
| --- | ---: | ---: | ---: |
| Left | 34 µs | 3.241 ms | 1.273 / 8.326 ms |
| Right | 44 µs | 3.089 ms | 1.158 / 8.117 ms |

The first two intervals use kernel log times. The last column starts
when userspace observed the ALSA XRUN. The register reads completed
sequentially and cannot time the physical cutoff. Both state pairs
changed from `2f 00` to `00 00` and stayed there on a second read
over 200 ms later. Analog status matched ordinary Stop. Event and
error bytes were clear.

Both runs had 108 valid feedback blocks at the trip and accepted
one more. All 108 timestamp intervals were 20 ms. With the streams
held open, the next block was rejected 20.654 and 22.595 ms after
the respective stop replies. Both reported success status, 1,280
bytes and matching token, map, address and endpoint. A [host
replay](build-validation.md#feedback-rejection-after-a-stereo-stop)
found five ways to produce the same report. The packet's map
matched the saved handle even when the live mapping had changed
in simulation. Neither rejection initiated the stop. Treat these
blocks as unavailable. The watchdog was disabled again after each
test.

#### Quiet speech and music on virx1220

**December 20, battery, diagnostic bypass.** The speaker voltage
and current tracked both earlier listening samples through the same
stereo route as the isolated pulses. Played 800 ms each of narration
and DJ audio from the fixed EQ render, with 20 ms ramps and a peak
of 96 counts. The two sides of the narration were identical. These
samples cannot independently confirm left and right.

All 250 feedback blocks passed. All 249 timestamp steps were 20 ms.
The delay giving the strongest positive correlation with the filtered
playback reference was 59 samples at 8 kHz (7.375 ms) on all eight
comparisons. This estimates relative electrical timing. The playback
and feedback timelines used median ALSA poll times.

| Clip | Left voltage / current correlation | Right voltage / current correlation |
| --- | ---: | ---: |
| Narration | 0.993 / 0.980 | 0.993 / 0.982 |
| DJ | 0.991 / 0.985 | 0.990 / 0.985 |

The [earlier activity threshold](#what-ordinary-playback-can-tell-us-about-feedback)
of 40 counts RMS covered 10 of 40 narration windows and none of the
40 DJ windows. Using 16 counts covered 24 and 20, respectively.
In these 44 windows both feedback readings exceeded the noise
threshold. Checking the readings 2 ms earlier or later added no
false alarms. Replacing voltage, current or both with held-out
quiet readings after Stop flagged all 132 substitutions at the
nominal alignment. The other 36 windows lacked enough drive to
judge a loss. A quiet input is not evidence of healthy feedback.

These measurements used the bypass graph without the factory pilot.
The [full-excerpt replay](build-validation.md#ordinary-playback-and-a-persistent-pilot)
found failures that the short samples missed. No hardware fault was
injected. The watchdog remained off.

#### Feedback reader shutdown

**December 20, offline.** In the pinned packet router, the receive
worker looks up the port under the service lock and drops that lock
before invoking its callback. Removing the port prevents a new
lookup. A callback that already has the pointer can still be running.
In a [two-thread replay](build-validation.md#feedback-reader-shutdown-tests),
the original release path reached the simulated free while the
callback was paused.

The private graph 105 candidate now stops accepting feedback before
Stop, cancels the timeout outside the reader lock and waits for the
receive worker on final close. A failed drain keeps the port and
graph reference and cancels the pending calibration. This requires
a sleepable caller holding no lock needed by the router. Waiting on
the shared worker can also delay close behind unrelated messages.
The ordinary release API retains its previous behavior.

The calibration reader now schedules its own 360 ms timeout. This
is a deadline for collecting 120 ms calibration periods, separate
from the [20 ms playback checks](#shorter-feedback-reads). Expiry
invalidates a pending result. It does not cut power to a speaker.

The four buffers hold 30,720 bytes. The DSP mapping rounds that to
32,768 bytes, which the reader now requires from its owner. Checking
the supplied size and waiting for Linux callbacks cannot establish
that the DSP has stopped writing. The test supplied host memory and
simulated the clock.

#### Matching DSP replies to speaker requests

**December 20, host replay.** The shared AudioReach command sender
serializes requests but accepts a reply with the expected opcode.
After a timeout, a reply to an earlier command can have that same
opcode. In a simulated unmap for graph 105, a successful reply for
graph 106 woke the waiter and returned success. The handle on 105
was still present. This demonstrates a weakness in the confirmation
check. We have no evidence that it caused a reset on the PZ13.

The private speaker candidate now uses a separate reply slot for
exclusive graph control and the monitor's map and unmap. It matches
a fresh request token, endpoint ports, domains, reply type and size.
A generic success response to a map cannot supply the required
nonzero handle. That revision still used the original sender for
module configuration.

The [buffer lifetime replay](build-validation.md#speaker-dsp-acknowledgments-and-buffer-lifetime)
used an allocation separate from the PCM ring. Four reads shared one
32 KiB mapping. After a successful Stop and callback drain, the host
required confirmation of both Close and Unmap before releasing it.
A failed Start followed by a confirmed Stop could also unwind.
Uncertain teardown retained the allocation and device reference
and blocked another exclusive open. There is no automatic recovery
from that state. Blocking a new open cannot stop a stuck amplifier.

The monitor has no live caller. The DSP must echo the control tokens
and accept the private mapping and graph. The actual IOMMU stream,
device lifetime across driver removal, pilot clock and feedback
timestamps still need verification. No calibration ran on the tablet.

#### Matching the speaker board to the feedback monitor

**December 20, offline.** The compiled PZ13 device tree routes
playback to backend 105. On SoundWire link 0 the left amplifier
has instance 0 and playback and feedback ports 1 and 10. The right
has instance 1 and ports 4 and 11. The codec reads this map before
registering its component. The sound card sets the name prefixes
before link initialization. In the [combined replay](build-validation.md#speaker-board-and-feedback-integration),
reversing codec discovery order preserved both temperature positions
in all 117 pairs. This does not establish the order of any saved
factory calibration.

The frontend owns the DMA mapping. Its two stream ID and mask pairs
are `0x1001/0x80` and `0x1061/0` on the same IOMMU. Both IDs end in
1 and neither mask changes that low nibble. The backend node has
no such property. The private monitor had copied the PCM driver's
one-cell lookup. It could select 1 even with an incomplete or
conflicting second entry. The PZ13 prototype now checks both pairs
and their shared provider before mapping. This keeps the same
selection on the current board and leaves the generic PCM driver
untouched. The VM ran the parser separately. The monitor still has
no live caller or independently verified pilot start time.

#### PZ13 speaker setup packets

**December 20, offline only.** The factory database contains 18 base
playback parameters and nine feedback parameters. Each stereo width
selects seven playback overrides. The two-speaker feedback selection
supplies five. Applying them over the base records in memory changed
only playback parameter `0x080011e8`. Its word at byte offset 4
follows the sample width (default 24 bits). At offset 20, both stereo
selections change zero to one. The meaning of that word and the
selection used during Windows playback are unconfirmed.

The private test built one topology per width. It kept the VI channel
map under driver control and omitted the per-module logging and enable
records from static data. The two logging widgets were still present.
The Linux widget loaders recovered all 16 playback and six feedback
records. The packet builder preserved the three nonzero two-byte
parameters when expanding alignment from four to eight bytes.

On the exclusive speaker graph the prototype checks the record layout
and key format fields before sending any settings. It matches replies
to individual configuration requests and preserves the registration
token for calibration events. It requests feedback enable first and
playback enable last, after the other settings have been acknowledged.
A failed exchange blocks preparation and requires graph closure.
Ordinary graphs retain the existing sender.

The [host replay](build-validation.md#speaker-configuration-reply-tests)
compared every static record with the test input. The driver does
not validate every coefficient. This gives no assurance that firmware
accepts the parameters, starts muted or enforces speaker limits. No
factory payload was added to the package or sent to the tablet.

#### Routing feedback replies during calibration

**December 20, host replay.** The previous configuration test called
the reply matcher directly. Routing the same messages through the
Linux packet router exposed two ways the private candidate could
accept a bad measurement. It checked ports and tokens on feedback
but ignored the source and destination domains. It also sent a failed
read acknowledgment to the setup waiter, which had no request pending.
If a matching data completion followed, the reader counted it.

In the [routed replay](build-validation.md#speaker-feedback-routing-tests)
the synthetic success event arrived at 2,114 ms. The last block was
due at 2,160 ms. A failed read followed by that block still let the
earlier code use the pair in normal setup. We have no evidence that
the tablet sends this sequence.

The revised monitor checks both domains and routes read results to
the outstanding feedback slots. An error or a truncated result for
a live read invalidates the attempt. A success acknowledgment alone
cannot supply samples. A late error for a retired slot is ignored.
Messages on this exclusive port no longer reach the ordinary PCM
client. No change was installed on the PZ13.

#### Calibration event order on the two speakers

**December 20, offline.** With the first 150 ms of one simulated
feedback pair missing, the factory DSP reported waiting on that
side and progress on the other at 115 ms. Both mirrored runs reached
paired success at 2,183 ms. The Windows host's last non-success rule
selects progress for `(6, 3)` and waiting for `(3, 6)`. Only the latter
reaches the client status callback at that step. The miniport skips
the save command for a nonzero callback status. The replay cannot
establish whether Windows keeps the graph open for the later success.

In the private Linux prototype a premature progress report could
discard the entire event, including a fault on the other speaker.
The reader could also ignore the wrong channel count or accept a
changed resistance after one speaker finished ahead of the other.
All three paths could subsequently publish a calibration if valid
events and clean samples followed.

The revised reader rejects a mismatched count on the current request.
Each speaker must advance from warmup through progress to success in
order. Repeats are allowed, but a speaker's first successful resistance
must remain unchanged while the other finishes. An invalid sequence
disqualifies the pair for that run. In [host tests](build-validation.md#speaker-calibration-event-order-tests)
all 36 invalid cases blocked normal setup before the first send.
All 12 controls passed. This check is separate from confirming the
physical speaker order, scaling and actual protection during playback.

#### Checking each resistance against the pilot

**December 20, offline.** A valid event sequence could still assign
the two successful resistance values to the wrong speakers. The
previous prototype accepted the exchange on all five synthetic load
pairs, including the case with the loads themselves reversed.

The private reader now uses the same 80 complete 40 Hz cycles it
already checks for signal quality. On each side it sums the dot
products of the voltage and current projections and divides by the
summed current power. It scales this in-phase ratio using that
channel's feedback gains and compares it with the reported resistance
plus the trace term. Both sides must agree before publication. The
2% tolerance relative to reported resistance is an experiment with
resistive loads. A real driver's impedance at 40 Hz can differ from
its DC resistance.

The [replay](build-validation.md#speaker-pilot-consistency-tests)
rejected all 140 altered results across two widths and both arrival
orders. A 5% error in one current channel present from startup still
passed when the DSP and reader saw the same biased input. Close
resistances can also hide a swap. An independent electrical reference
is still needed to establish scale and physical speaker identity.

#### Feedback during normal playback on graph 105

**December 20, offline.** In the private prototype, calibration
required a reader before graph Start. Normal playback could use
the resulting resistance pair with no reader at all. Reproduced
this at both 16 and 24 bits through a simulated DSP transport.

The revised branch requires an attached reader with four pending
reads before Start and checks its state again after the Start reply.
Calibration still requests 18 blocks of 120 ms. Normal playback
requests 1,280 bytes every 20 ms at 8 kHz, retaining the same four
buffer addresses. A reply must match its request and the expected
sample time. The reader copies one block before inspecting it and
checks each voltage and current input against the last 24 blocks.
An input that stays constant, reaches a signed limit or repeats
within a two-count span of differences triggers a stop request.
The same applies if the calibration is revoked.

Resetting a 60 ms timer on every block missed a steady stream of
late readings. At 22 ms per block the host fell 40 ms behind after
20 intervals, despite a perfect sequence of DSP timestamps. The
revised check compares elapsed host time with sample time across
the last 24 arrivals and rejects differences of 40 ms or more in
either direction. Alternating 18 and 22 ms intervals passed.
These are experimental timing choices. A regular waveform could
also trigger the repeat detector, and new noise could mask a loss.

The receive callback records the error. A separate worker requests
Stop so the receiver can process the reply. Ordinary Stop and Close
wait for that worker and reuse its result. An unconfirmed stop
prevents reuse of the mapping. See the [host replay](build-validation.md#normal-playback-feedback-tests).

This prototype has no live caller. It still needs a verified time
origin and a [startup check](#when-can-the-first-speaker-buffer-leave-alsa)
on the physical graph before any audible output.
Queuing reads does not establish that the sensors are working.
The timeout is a detection threshold. A pending Start, a busy command
sender or an unresponsive DSP can delay or prevent a physical stop.
The [20 ms tablet run](#twenty-millisecond-feedback-on-vi201220)
used a separate bypass graph.

#### Matching replies on the playback frontend

**December 20, host simulation.** The private graph 105 prototype
checked its own DSP command replies. Playback frontend 1 still used
the ordinary waiter, which accepts a reply for the same command
regardless of request ID. The [earlier diagnostic fix](#matching-the-dsp-reply-to-the-current-stop)
was on a different branch. Replaying a previous Stop success while
withholding the current reply let the frontend reopen. Losing the
Start reply also let it reopen. Linux counted no active stream,
skipped Stop and left its fragment descriptors allocated.

The private revision now reserves frontend 1 for one opener on the
PZ13 speaker test topology. Open, Prepare, Start, Stop and Close
reuse the backend's request matcher. An unconfirmed Start triggers
a separate Stop. Even a successful cleanup cannot exclude a late
Start, so further supervised opens are blocked. A failed format
or Prepare releases the descriptors and requires a fresh open.
The PCM close callback returns the Stop or Close error. The
[host tests](build-validation.md#playback-frontend-management-replies)
do not establish whether that error reaches applications.

In the simulation, withholding both Start and cleanup Stop replies
left the DSP model active and Linux refused to reopen. The model
deliberately leaves the physical effect of graph destruction unknown.
The shared command lock can delay a Stop while another command waits
for a reply. This change supplies no deadline for hardware shutdown.
That test excluded memory mapping and format replies.
No corresponding failure has been observed on the tablet.

#### Verifying the fixed playback buffer

**December 20, host simulation.** Linux maps the speaker ring before
opening the playback graph. The ordinary path accepted delayed Map
and Unmap replies for the same graph. When the simulated buffer moved
by 4 KiB, a cached handle also let Map succeed without contacting the
DSP. We have no evidence of this happening on the PZ13.

The private frontend now matches each mapping reply to its request
and records the returned handle separately from the ordinary cache.
It checks the graph, DMA address and allocation size before writing
startup silence. The [replay](build-validation.md#fixed-playback-buffer-tests)
used the verified handle throughout playback even when the ordinary
cache pointed elsewhere. An uncertain mapping blocks further opens.

During card removal, `q6apm_audio_remove()` attempts Unmap before
destroying the topology. If it fails, the later PCM cleanup can no
longer find the graph. ALSA then frees its backing memory even with
the old handle still present. A lost Map reply poses a similar risk
because Linux might never have received a handle.

In a [separate replay](build-validation.md#playback-buffer-removal),
the prototype remembered the device and address before sending Map.
If cleanup could not confirm release, it cleared and retained the
matching allocation and blocked reuse on that APM instance. This
costs 516 KiB and a device reference in the test. There is no safe
reclaim path yet. A device reference alone cannot guarantee that the
IOMMU mapping survives unbind. Already queued sound could still play.

#### Confirming the speaker format

**December 20, host replay.** The PCM module sends its output format
through the audio manager. The shared-memory writer sends its input
format directly to the playback endpoint. Both use `APM_CMD_SET_CFG`.
The two original waiters each accepted an earlier success on their
own route when the current reply was missing. That could let setup
continue without confirmation of the requested format. We have no
evidence that this has happened on the tablet.

The private revision gives each request on the supervised frontend
a separate token. Both routes check the token, command, ports,
domains and result size. Failure requires closing the stream. The
[packet tests](build-validation.md#speaker-format-acknowledgments)
also checked stereo channel order and the 32-bit container used for
24-bit samples. The DSP still needs to demonstrate that it echoes the
token on each route. A successful acknowledgment alone cannot prove
what reached the physical speakers.

#### Waiting for the first speaker write

**December 20, offline.** The prototype queued four feedback reads
and armed the 60 ms timeout as soon as the test harness attached the
monitor to the prepared graph. An application can prepare a stream
well before it fills the ring. In the [delayed trigger replay](build-validation.md#delayed-speaker-trigger),
every wait of 60 ms or more expired the reader before the backend
started. The write returned the number of frames already copied
even when Start failed. Testing the write count alone missed this.

The private normal playback path can now reserve the mapping at
Prepare and defer the clock query, four reads and timeout until
the LPASS trigger. It checks the PCM owner, device, stream selector
and buffer handles before starting and again before connecting
the reader to the output. Calibration retains its separate timing.
The test supplied a synthetic reference at the trigger. No live
source supplies that reference yet. The actual stream still needs
an independently verified first-frame time. This change preserves
the 36 quiet blocks required before application audio.

The backend also accepted a successful cleanup Stop after an
unconfirmed Start as enough to release its mapping. As on the
[frontend](#matching-replies-on-the-playback-frontend), a late Start
could still arrive. The private backend now retains the buffer
on an uncertain Start even if Stop succeeds. This can prevent
reopening. Retaining memory cannot establish physical shutdown.

#### Preparing stereo playback in PipeWire

**December 20, ARM64 VM.** The private speaker driver previously
offered formats that it would reject later during Prepare. The
supervised playback path now advertises two channels at 48 kHz with
480 or 960 frames per period. It retains the ordinary 16-bit and
24-in-32 formats. [Negotiation tests](build-validation.md#alsa-limits-for-supervised-stereo)
showed why the actual ALSA parameters matter. With the settings
from the stereo EQ trial, PipeWire requested 960 frames and ALSA
used 480. The existing four-slot profile needs a matching stereo
profile before this path can be used on the desktop.

PipeWire's ALSA sink prepared the stream during format setup and
again at startup, before writing any frames. The prototype treated
that second call as reuse of a stopped stream. The revised driver
leaves the prepared graph alone if no data has been committed,
neither pointer has advanced and no start, failure or close request
has occurred. A used or failed stream still requires a fresh open.

The SPA Start command returned success under both rules. With the
old rule ALSA returned a broken pipe and accepted zero frames. With
the revision PipeWire queued 960 frames of silence at each width.
This confirms the first write in a VM. The VM has no physical DSP,
amplifier or speaker feedback.

#### Reopening the speaker after an idle interval

**December 20, ARM64 VM.** The supervised driver requires a new
open after Stop. Two players arriving close together exposed a
second compatibility issue. The server kept the stopped PCM open
between players and tried to prepare it again. The second client
could connect, but ALSA rejected every attempt to restart the
used stream.

The experimental stereo profile now requests
`node.suspend-on-idle = true` for the built-in speaker. This lets
PipeWire close the PCM when the last client leaves. Both clients
then started on separate opens in the [VM comparison](build-validation.md#reopening-the-supervised-pcm-from-pipewire).
This property controls the audio node independently of system sleep.
It also means each new open pays the full startup delay. The
ordinary four-channel desktop profile has not changed.

Using timed guest devices, both 240 ms clips reached the intended
channel even when the second player launched immediately after the
first exited. The first active period ended about 30 ms after
Start on the control and 750–751 ms after Start with the modeled
feedback wait. Canceling during the wait produced no output in
the guest. These are simulated timings.

The first timer advanced even when the player had supplied only
part of a period. When it ran past the data, PipeWire kept
trying Prepare on the same failed stream. Playback resumed only
after the player closed and a fresh one opened. The following
test distinguishes that artificial underrun from the behavior
of a device that waits for whole periods.

#### Short gaps between speaker sounds

**December 20, ARM64 VM.** The modeled 720 ms wait occurs when
the PCM starts. A single player sent two 240 ms sounds separated
by 250 ms or 1.5 seconds of zeros. Both reached the expected
channels with one startup wait per pair. An application such as
a game can keep its stream active through quiet passages. These
trials did not measure input-to-sound latency.

The [idle policy comparison](build-validation.md#cancelling-a-speaker-start)
also tried keeping the PCM running for a second after the last
client left. A second player could reuse the stream. However,
after the first player was killed during startup, the PCM sometimes
consumed part of the cancelled sound. Suspending WirePlumber also
delayed closure beyond the timeout. Keep immediate close in the
private prototype. Do not rely on a session timer to discard queued
sound or enforce a shutdown deadline.

#### Counting completed speaker frames

**December 20, ARM64 VM.** A delayed first write exposed a separate
cause of false underruns. After the 720 ms wait, the first completion
reported the last sample index, 479. ALSA expected the next frame,
480. With no recent position query, `snd_pcm_update_hw_ptr0()`
interpreted the short position as a missed wrap. It added the
3,840-frame ring and counted 4,319 frames played on the first tick.
Only 3,600 had been supplied. The same error occurred with 960-frame
periods. Ordinary PipeWire polling masked it in the control run.

The private supervised PCM now counts the full completed period
and reports zero at the ring boundary. Ordinary playback, recording
and push/pull paths keep their existing behavior. In the
[VM comparison](build-validation.md#speaker-position-after-a-delayed-start),
pausing PipeWire across the first completion stopped the original
stream. The revised one finished without a restart. The guest still
stopped on an invalid position or a genuinely empty ring. Prepare
could not revive the failed stream.

Pausing the server mid-clip left a partial period waiting for more
data. Playback continued after the pause, with higher peaks in two
of four trials. All four unfiltered trials retained the original
peak. With the EQ active, a deliberate 256-frame gap in the test
tone also raised peaks. Fading both edges for 5 ms kept all 16
controlled cases within 0.6 dB of the expected 800 Hz response.
The test knew where each gap would occur. A live fade before an
unexpected interruption would need advance notice or buffering.
No fade, lookahead or EQ change was installed.

The guest used a timer in place of the DSP. It did not run the
electrical feedback or amplifier shutdown paths. A successful
client exit cannot establish continuous audio.

#### Slow drift in speaker feedback

**December 20, offline.** A 21 ms arrival interval looks acceptable
over 24 intervals. It adds only 24 ms to the 20 ms schedule, below
the 40 ms limit. After 500 blocks the same stream was **499 ms late**
relative to the first arrival. The simulated DSP timestamps advanced
by exactly 20 ms each time. The previous reader accepted every block.

The private reader now keeps the short check and tracks two running
totals for excess delay and excess advance. Shorter intervals can
pay down delay, but cannot build credit against a future stall.
Each total resets at zero and trips at 40 ms. The experiment allows
10 µs per 20 ms interval for clock differences (500 ppm). Sustained
drift within that allowance remains invisible to this test.

Accumulated delay also reduces the time allowed for the next reply.
After the first normal feedback block, the reader uses elapsed
nanoseconds to check this deadline on callbacks and before writes.
Rounding to timer ticks alone caused both early stops and late
writes in [host tests](build-validation.md#slow-feedback-and-timer-resolution).
The worker still depends on kernel scheduling. A send already in
progress can finish, and previously queued audio may play.

This compares host arrival times with the expected sample count.
It cannot detect a fixed delay present on the first block or stale
estimates inside the DSP. The tolerance needs validation against a
sustained physical run before deployment.

#### When can the first speaker buffer leave ALSA?

**December 20, offline.** The monitored backend could start with
four reads pending while the frontend submitted audio before a single
reply. In the first revision the frontend refused writes until both
graphs were paired and 36 consecutive quiet blocks passed. This worked
when the test started both graphs manually. It broke automatic startup.

On the pinned kernel, the frontend starts during prepare. The LPASS
backend starts on trigger. In the normal ALSA write path,
`pcm_lib_apply_appl_ptr()` calls the driver's acknowledgement before
checking the start threshold. A negative acknowledgement rolls back
the application pointer. Refusing the initial write with `-EPIPE`
caused an underrun in replay. Returning `-EAGAIN` would also prevent
that write from reaching the start threshold.

The second revision accounts for committed frames in the existing PCM
ring. This lets ALSA trigger the backend while the driver withholds
audio. A simulated owner pairs the two graphs and requests delivery
after feedback qualifies, even if the application filled the ring
and never writes again. Each successful period advances the DSP slot.
A failed send ends the session so a partial batch cannot replay.

The 36 blocks take 720 ms at the requested cadence. This experimental
delay would be noticeable on each cold start. The test checks variation
around the mean and compares all four inputs with each other and with
the preceding 24 blocks. It can detect copies with a bias or reversed
sign. It cannot establish absolute gain, temperature or safe excursion.
The cross-channel check ends before music can make two channels alike.

The [initial host tests](build-validation.md#speaker-startup-and-alsa-commit-order)
serialized delivery, Stop and teardown. The next revision moves
delivery into the driver.

#### Releasing queued speaker audio from feedback

**December 20, offline.** The pinned kernel shares the frontend PCM
runtime with the backend in `dpcm_be_dai_startup()`. The Qualcomm
DPCM link uses a mutex for the stream lock. The private prototype
allows one owner and checks that the backend sees the same runtime.
It refuses an atomic PCM or a different owner. The selected stream
requires a fresh open after Stop and does not advertise pause or resume.

The receiver queues work when the 36th quiet block passes. Each
worker invocation rechecks the session and sends at most one period
under the stream lock. Additional commits can queue more work.
Feedback loss also schedules work when the application has no pending
frames. The worker reports the failure to ALSA after releasing the
stream lock because `snd_pcm_stop_xrun()` acquires that lock itself.
Close disconnects the receiver and joins the worker before releasing
the stream state.

In [threaded replay](build-validation.md#speaker-delivery-and-stop-ordering),
Stop winning the lock prevented the first submission. When the simulated
transport already held the lock, that send finished. No further periods
were submitted after Stop took the lock. A real send can block and
previously submitted data may still play. This test sets no bound on
physical shutdown time.

The tests still provide the DMA mapping and timestamp origin.
The worker and DSP stop path have not run together on the tablet.
The next revision supplies digital silence during the initial check.

#### Limiting queued audio during feedback loss

**December 20, offline.** The driver could submit an entire ALSA ring
as soon as the startup check passed. With eight 20 ms periods that
put 160 ms of sound in the hands of the DSP. When feedback stopped
but playback completions continued, the application could keep
refilling the ring until the watchdog fired. The [queue replay](build-validation.md#speaker-queue-during-feedback-loss)
counted up to 200 ms of newly submitted audio during that interval
at normal completion rates. A delayed Stop cannot recall those writes.

The private revision lets Linux submit at most 40 ms of application
audio initially. Each valid 20 ms feedback block permits up to 20 ms
more. Every outstanding write still counts against the limit, even
when the feedback block arrives first. Playback acknowledgments alone
cannot release another period. A blocked period stays in the ALSA
ring until feedback lets the worker try again. Silence during startup
has its own two buffers.

This bounds new submissions after the last accepted feedback block.
Earlier acknowledged data can still be inside the DSP. Plausible
stale feedback can also release more audio. The test establishes no
physical cutoff time. In the delayed trials the smaller queue emptied
before a valid reply at 41 or 59 ms. This could cause a gap even
without a watchdog error. The 40 ms choice needs timing measurements
on the combined graph before use.

#### Resuming speaker writes after a gap

**December 20, offline.** An empty playback queue exposed a gap in
the 40 ms submission limit. The driver checked freshness at startup
but could use the entire allowance after a pause, even if the next
feedback block was already overdue. In the [refill replay](build-validation.md#speaker-refill-after-a-pause),
the old worker sent 20–40 ms of new audio in all 252 overdue cases.

The private revision checks the counter timestamp at Linux router
receipt before each application write. The latest validated block
must be less than 20 ms old. A late callback cannot make an old
receipt fresh. The worker leaves the samples in ALSA and waits for
another valid block. A repeated or backward receipt timestamp fails
the stream. The original startup checks and queue limit still apply.

A stream of valid blocks delayed by one period kept the first
revision waiting. The revised deadline check rejects an unresolved
wait at 60 ms, even if callbacks continue. The existing timeout
for missing feedback can act earlier. This is a software decision
at the next check. Scheduling, transport and the amplifier determine
when output actually stops. A send already in progress can finish.

Router receipt does not establish when the DSP sampled the speaker.
A plausible old signal in a newly arrived packet can still pass.
The combined graph needs a driven timing measurement before relying
on these thresholds. The installed speaker path is unchanged.

#### When playback and feedback stall at different times

**December 20, offline.** Suppose playback stops acknowledging
buffers and two more valid feedback blocks arrive 20 ms apart.
The playback queue still has an outstanding write. A later check
can see both deadlines, but the old worker scheduled itself using
only the last feedback. If both paths then go silent, the next
check can be 40 ms late even with an ideal scheduler.

The private reader now uses the earliest active deadline for both
the check and the next wakeup. Idle playback with no outstanding
writes still has no completion deadline. In the [stall replay](build-validation.md#staggered-speaker-stalls)
the revised worker requested Stop at the playback deadline in
all 8,960 cases. No application write followed the stall in either
revision. The timing change concerns when Stop is requested. A
delayed worker, a blocked send or an unresponsive DSP could still
delay physical shutdown.

#### Keeping the first audio samples through speaker startup

**December 20, offline.** A [feedback-only open](#feedback-driver-on-vicheck1219)
failed on the first reply. Both successful opens on that boot had
playback running first. A [later cold start](#twenty-millisecond-feedback-on-vi201220)
also failed with silence already playing. Neither diagnostic used
the combined graph. The observations justify testing silence at
startup and leave the first failure unexplained.

The earlier diagnostic discarded the application's opening samples
while it sent zeros. The new private revision holds those samples
in the ALSA ring and reserves two 8 KiB slots after the last page
mappable by the application. Both slots must fit inside the existing
fixed DSP mapping. The driver checks the selected slot for zeros
before each submission. The DSP must acknowledge each request in
order, with the correct token, endpoint, address, mapping and status.
Only an acknowledged application period advances the ALSA position.

Release requires 36 quiet feedback blocks and acknowledgements for
at least 720 ms of zeros. All outstanding zeros must drain first.
The test caps submissions at 800 ms of zeros. In one simulation a
60 ms worker delay let two requests drain between refills. The gap
checks passed repeatedly. After 920 ms only 260 ms of silence had
been acknowledged, and the old code eventually released the first
application buffer at 2,525 ms.

The revision compares the elapsed time since the first silence reply
with the duration implied by the reply count. It rejects a difference
of 40 ms or more in either direction and checks an overall 840 ms
startup limit from pairing. These experimental thresholds can reject
healthy streams if the DSP batches replies. They do not bound physical
shutdown time. The [host timing sweep](build-validation.md#startup-with-separate-silence-buffers)
measured 722–767 ms to the first application submission. This delay
would be audible at a cold start. No change to desktop audio.

The 720 ms comes from six 120 ms blocks in an earlier diagnostic.
At 20 ms per block, a cold start needs 25 blocks to compare the
newest reading with one 24 blocks earlier. This gives one chance
to see that lag. The current 36 blocks give 12. The [shorter
window tests](build-validation.md#feedback-at-the-first-application-write)
do not establish either duration as a thermal safety requirement.

The previous reader stopped checking for copied inputs at block 36
even if silence was still queued. The revised reader keeps checking
until the transport accepts the first application buffer. It also
keeps the overall startup deadline active until then. The sender
checks for a latched fault under the same lock before each write.

#### Feedback queued across the first speaker write

**December 20, offline.** A feedback reply can already be in Linux
when the first music write starts. The router worker might process
it only after the write finishes. The old reader then skipped the
quiet checks. In the [boundary replay](build-validation.md#router-receipt-during-speaker-startup)
this let all 304 simulated faults through.

The revised prototype uses the [router timestamp](#feedback-timestamps-on-virx1220)
and reads the same Linux counter around the first music send under
the reader lock. Replies received before the send still undergo
the quiet checks. A fault stops subsequent writes. One period had
already left Linux in the replay. Replies received during the send,
including either endpoint, undergo the general checks and cannot
release more audio. Only receipts strictly after the send can free
queue space. Likewise, the initial count of 36 quiet blocks excludes
replies received before or at completion of the first zero send.

This comparison needs no DSP clock offset. It cannot identify a
quiet block still inside the DSP or transport when the send finishes.
The driver can still accept a copied input in that interval. Applying
the quiet checks to music risks rejecting valid correlated stereo.
Relating feedback to played samples still needs a measured delay
and its uncertainty. The combined graph remains untested on hardware.

#### Waiting for feedback after the last silence acknowledgment

**December 20, offline.** The previous check still let the driver
start music while a feedback block was overdue. In the private
prototype, the sender now checks elapsed time since the last validated
block plus the accumulated delay from the [drift check](#slow-drift-in-speaker-feedback).
At 20 ms or more, it leaves the application's samples in the PCM
ring. A validated block schedules another attempt. The original
timeout and startup deadline still apply.

That caught faults when the first write was attempted after 20 or
39 ms. At 19 ms, the write went out just before the next block
arrived. The revised sender also waits for one validated block that
reached the Linux router strictly after the driver processed the last
silence acknowledgment. A reply already queued at that point cannot
release the first period. [Paired timing tests](build-validation.md#first-speaker-write-after-silence)
measured a median of 9 ms extra at startup. This adds no wait to
steady playback.

The check assumes that feedback continues after the DSP acknowledges
the last zero buffer. If it stops, the replay times out without sending
music. A block received after the acknowledgment can still contain
older samples. Delaying the worker 19 ms after a good reply and
placing a simultaneous copy just after the first send reproduced the
remaining ambiguity. The extra wait cannot establish physical sample
alignment or replace calibration.

All 24 permutations of the four synthetic inputs passed the quiet
test. It checks for variation and some forms of duplication. It
cannot identify the speaker, validate the resistance reference or
confirm that the DSP limiter is active. A separate check of the
feedback link and limiter state is needed before relying on either.

Before relying on this path, measure the actual write reply layout,
cadence, first feedback contents and sample clock on the combined
graph. The test supplied all four. A write acknowledgement establishes
neither playback at the speaker nor active thermal protection.

#### Recognizing quiet samples after music starts

**December 20, offline.** The [speech and DJ model](#what-ordinary-playback-can-tell-us-about-feedback)
shows why similar live inputs alone cannot establish a fault.
Comparing all four inputs against one another and their history
with a two-count tolerance would have flagged another 3,197 healthy
blocks in the periodic noise model. All of these matches involved
the same measurement on opposite speakers. Comparing voltage only
against current still gave false alarms under other noise conditions.

The private reader instead marks each of the 24 history slots that
passed the quiet check. A program block matching any input from
one of those slots, up to sign, a constant offset and one count
of variation, is rejected before it can release more audio. A slot
loses its mark when overwritten. After 480 ms of program feedback
all startup references have expired. Only one 32-bit mask was added
to the reader. No additional samples are retained.

In the [host replay](build-validation.md#quiet-history-during-playback)
the check caught 2,400 substitutions from retained quiet slots. It
added no stops in the tested speech and music sequences. It still
accepted 2,400 substitutions from simultaneous or earlier program
inputs. The existing same-input repeat detector also stopped some
healthy synthetic sequences. The monitor remains experimental.

#### Incomplete writes to the feedback buffer

**December 20, offline.** A correct length, fresh request ID and
advancing timestamp can accompany an incomplete buffer. On the first
use of a slot, a missed write leaves its initial value. On reuse it
can leave a plausible reading from 80 ms earlier. The existing
whole-block comparison accepted every simulated single-sample omission.

The private graph 105 prototype now fills the 1,280-byte feedback
destination with signed −32,768 before each normal read. This value
already fails the clip check. Only a free slot may be marked, after
copying the previous readings and before handing it to the DSP. The
marker never goes into playback or calibration buffers. In the
[host tests](build-validation.md#incomplete-feedback-writes) all
10,240 omissions were rejected. A missing low byte still escaped.
The test cannot distinguish a missed write from clipping. DMA
ownership, visibility and timing remain unverified on hardware.

There is a second limit. A generated 1 kHz waveform at 8 kHz
repeated every eight samples. Writing it again in full and copying
the previous 20 ms block gave identical readings. The repeat check
stopped both streams. The buffer marker cannot establish whether a
fully written input is fresh. The next pulse test can count repeat
matches during the steady part of each tone separately from other
blocks without changing the stop rule.

#### Matching playback and feedback channel counts

**December 19, offline.** The PZ13 playback protection module rejects
the factory stereo profile when initialized for four channels. This
limits how we can add protection to the current four-slot speaker PCM.
It does not explain the sound of the current EQ, which runs without
that protection module.

An earlier 48 kHz, 16-bit tablet trace showed the frontend converter
requesting FL, FR, LS, RS and the backend converter requesting FL, LB,
FR, RB. The playback DMA mask was `0xf`. The [desktop rule](../userspace/90-pz13-speaker-eq.conf)
puts left and right in slots 0 and 2. Selecting the first two input
slots would discard the right signal. These packets describe requested
formats and cannot establish how a different graph will mix samples.

The private [monitor graph](#linux-feedback-monitor-prototype) initially
copied all four playback slots into the feedback source. The strict VI
handler rejected that format. Giving feedback its own two packed words
fixed that packet while preserving the four-slot playback packets.
The playback protection module still needs a matching channel count.

The firmware media handler copies the active channel count into the
static configuration. The dynamic configuration helper compares it with
the count at offset `0x118` in the supplied record before calling the
setter. In [eight emulated trials](build-validation.md#december-19-2026-speaker-graph-channel-checks)
with ASUS tag `0x0401000a`, both matched counts passed at 16 and 24 bits.
Both mismatch directions failed at each width. A four-channel record
passing this check says nothing about its suitability for two amplifiers.

The final bench candidate requires native FL, FR at 48 kHz on the PZ13
protection graph. It rejects four slots before sending media settings.
With two channels, the existing VI format override suffices. These
fields matched the ASUS records at both playback widths.

| Path | Format | Mapping |
| --- | --- | --- |
| Playback | 48 kHz, 16 or 24 bits | FL, FR, DMA mask `0x3` |
| Feedback | 8 kHz, 32 bits | Two packed words, DMA mask `0x3` |
| VI unpacking | Four readings | Channel IDs 1, 2, 3, 4 |

The [direct stereo trial](#native-stereo-eq-and-diagnostic-playback)
confirmed both electrical paths on a modified topology. The installed
four-slot rule still matches the normal desktop configuration.
The generic Q6APM playback driver allows two to eight channels,
and the WSA AIF1 playback interface advertises one or two. The
board topology further restricts MultiMedia2 to four. The
[quiet stop test](#watchdog-stop-during-quiet-playback) has a stricter
limit. Its armed watchdog accepts exactly four playback slots and
checks a pattern in slots 0 and 2. A native stereo test cannot use
that test mode unchanged or inherit its cutoff result.
Neither emulation nor packet matching establishes safe power limits.

#### Native stereo EQ and diagnostic playback

**December 19, offline.** The [speaker rule](../userspace/90-pz13-speaker-eq.conf)
kept the same 22 filters and trim when a simulated ALSA sink changed
from four slots to two. With left and right played separately, the
active output samples matched exactly over the measured second per
side. The opposite side was silent. This checks the graph with the
channel positions supplied to the test nodes. It leaves actual UCM
negotiation and physical speaker routing open.

A [second test](build-validation.md#december-19-2026-speaker-channel-negotiation)
started with four channels and applied WirePlumber's rule matcher
before creating the simulated ALSA node. The active format and the
file PCM agreed on the following layouts. Slot numbers start at zero.

| Rule on the speaker node | Active format | Left / right slots |
| --- | --- | --- |
| Installed map | FL AUX0 FR AUX1 | 0 / 2 |
| Change only the position list to FL FR | FL FR RL RR | 0 / 1 |
| Request two channels and FL FR together | FL FR | 0 / 1 |

Changing the labels alone can leave the backend at four channels
with the right signal in a slot that the current tablet setup does
not use for right playback. A stereo trial must request both the count
and the positions and verify the running format before testing routing.
The matching EQ response on its own cannot identify the active slots.

The [diagnostic stop test](#watchdog-stop-during-quiet-playback)
previously required 7,680 bytes per playback period. Stereo halves
that to 3,840 bytes. Both still represent 20 ms at 48 kHz. The
feedback block stays at 7,680 bytes for 120 ms. A private candidate
checks the playback size against the negotiated slot count, checks
the entire isolated pattern and tags each write using the same
stride. The expected right channel moves from index 2 to index 1.

Before allowing the longer 800 Hz tone, the candidate looks for
the preceding 1,200 Hz reference on the selected amplifier. It uses
the [provisional response limits](#checking-both-speaker-responses-before-playback)
in two adjacent 10 ms windows in the same block. The first window must
start 30–50 ms into the expected pulse, estimated from playback replies.
The opposite pair must stay quiet during the reference check. This is
specific to the fixed 96-count test. It cannot validate arbitrary music.

An early version counted a matching pitch anywhere in a returned block.
In a synthetic right-channel sweep, feedback shifted 120 ms early
passed 45 of 120 alignments. With window timing and the stricter
electrical checks, no tested shift of 40 ms or more passed. A 20 ms
shift still passed 112 alignments early and 108 late. Reversing both
readings together passed every [modeled double inversion](build-validation.md#december-19-2026-native-stereo-diagnostics).
The check cannot establish absolute polarity or rule out all stale data.

**Read-only check on viwatch1219-cut.** The tablet's board-specific
UCM entry selects `Qualcomm/x1e80100/PZ13-HiFi.conf`. Its speaker
section sets `PlaybackChannels 4` on PCM 1. The account chooser's
suspended PipeWire sink advertised S16_LE at 48 kHz with positions
FL AUX0 FR AUX1. The installed EQ matched the repository fragment
byte for byte. The profile selects RX0 and RX1 on the WSA macro.
These selectors alone do not tell us how two PCM slots reach the
amplifiers. All PCMs were closed, the watchdog and diagnostic switches
were off and the full mixer checksum matched the earlier restoration.

The [direct stereo fixture](build-validation.md#december-19-2026-direct-stereo-preparation)
separates ALSA hardware negotiation from the desktop configuration.
On viwatch1219-cut the direct ALSA call to select two channels on
MultiMedia2 returned `EINVAL` after selecting interleaved S16_LE.
This happened before applying hardware parameters, sending any
silence or opening feedback. No pulses ran. The mixer checksum
matched after cleanup, all PCMs closed, SoundWire suspended and
the diagnostic switches returned to their original values.

**Where the channel count is fixed.** The verified diagnostic topology
has these PCM capability fields. The two-channel MultiMedia1 entry
is a different route. Selecting it would change the experiment.

| PCM | Direction | Rate (Hz) | Channels |
| --- | --- | ---: | ---: |
| MultiMedia1 | Playback | 48000 | 2 |
| MultiMedia2 | Speaker playback | 48000 | 4 |
| MultiMedia3 | Feedback capture | 8000 | 2 |
| MultiMedia4 | Microphone capture | 48000 | 1–4 |

Lowering just the MultiMedia2 minimum to two in a temporary copy
preserved the four-channel maximum and every other decoded field.
The [one-shot stereo test](build-validation.md#december-19-2026-direct-stereo-boot)
used that copy with the same kernel. Direct ALSA offered 2, 3 and 4
channels. The test selected exactly two and verified the running
format at 48 kHz, S16_LE. Silence passed with a maximum AC RMS of
1.71 counts on any feedback lane over 16 reads.

Each 240 ms pulse drove one channel at 96 peak counts. Each row
summarizes 22 qualifying 10 ms windows. V and I are median tone
amplitudes in raw counts, with voltage phase relative to current.
The last column is the largest response at the same pitch on either
undriven lane over all windows.

| PCM slot | Pitch | Responding amplifier | V | I | Phase | Opposite peak |
| ---: | ---: | --- | ---: | ---: | ---: | ---: |
| 0 | 800 Hz | Left | 59.63 | 45.50 | −10.98° | 0.77 |
| 1 | 1,200 Hz | Right | 59.45 | 48.08 | −3.06° | 0.64 |
| 0 | 1,200 Hz | Left | 59.74 | 49.08 | −3.52° | 0.73 |
| 1 | 800 Hz | Right | 59.46 | 43.88 | −10.51° | 0.61 |

The return pair followed the selected side at both frequencies.
The phase at each pitch was within 0.1° of the earlier four-slot
TOP 3 readings at the displayed precision. This establishes electrical
routing for the two-channel test. No microphone was used. The desktop
still requests four slots, the four-slot watchdog stayed off and no
factory protection module ran. Verify the physical stop separately
on stereo before relying on it. Keep the installed EQ and gain limits.

#### Native stereo EQ at the amplifiers

On the same diagnostic boot, a [temporary PipeWire session](build-validation.md#physical-stereo-eq-check)
sent the same four 96-count pulses through the speaker EQ. The table
shows the change in median voltage and current tone amplitudes in dB
relative to direct playback on the same side at the same pitch.

| Side | Pitch | Predicted | Voltage | Current |
| --- | ---: | ---: | ---: | ---: |
| Left | 800 Hz | −9.002 | −8.964 | −9.032 |
| Left | 1,200 Hz | −6.884 | −6.879 | −6.864 |
| Right | 800 Hz | −9.002 | −8.966 | −8.900 |
| Right | 1,200 Hz | −6.884 | −6.854 | −6.900 |

All eight measurements were within 0.11 dB of the predicted response.
After normalizing to the unfiltered readings, the 1,200 Hz response
exceeded the 800 Hz response by 2.000–2.168 dB across the four lanes.
That distinguishes the measured response from a flat volume change.
The largest opposite-side peak at the driven pitch was 0.895 count.
This verifies two electrical test points. No microphone was used.

PipeWire negotiated 480-frame hardware periods despite the requested
960. The running diagnostic watchdog expects 960 frames and an exact
unfiltered pattern. A [host-only revision](build-validation.md#playback-period-and-feedback-checks)
handles both period sizes. The fixed pattern still excludes filtered audio.

#### Comparing filtered playback with amplifier feedback

On the same diagnostic boot, the [paired check](build-validation.md#paired-stereo-measurement)
measured the stereo PCM sent through ALSA and both electrical returns
during each pulse. The 96-count source became about 34 counts at 800 Hz
and 44 at 1,200 Hz. Both are below the diagnostic drive threshold of
64. Treating the original source level as the amplifier input would
mistake the cut from the EQ for reduced speaker response.

For each stream, locate the pulse onset in 10 ms windows. Compare the
18 windows starting 30 through 200 ms after onset. For each window,
multiply the voltage and current tone amplitudes by 96 divided by the
filtered PCM tone amplitude. The table gives medians in digital counts
and the phase of voltage relative to current.

| Side | Hz | Filtered PCM | Normalized V | Normalized I | V vs I |
| --- | ---: | ---: | ---: | ---: | ---: |
| Left | 800 | 34.029 | 59.713 | 45.579 | −10.985° |
| Right | 800 | 34.029 | 59.568 | 44.245 | −10.692° |
| Left | 1,200 | 43.636 | 59.551 | 48.958 | −3.399° |
| Right | 1,200 | 43.636 | 59.490 | 48.042 | −2.858° |

All 72 windows passed the provisional amplitude, ratio, positive
correlation and tone energy checks. Both lanes on the idle side stayed
within 8 counts AC RMS. The largest difference between the eight
normalized medians and the direct stereo medians was 0.073 dB when
rounded up. Using the other speaker's healthy magnitudes also passed
the offline amplitude test. Checking that the idle side stays quiet
is essential for these isolated pulses.

The streams were aligned by their separate onsets. This measures
steady response and cannot establish absolute latency or detect a
replayed pulse by itself. A live monitor still needs matching playback
and feedback timestamps, evidence for both speakers playing together
and tests with ordinary audio. The watchdog remained off.

#### Relating the response to acknowledged playback

The [offline watchdog experiment](build-validation.md#filtered-signal-and-reply-tests)
uses the samples copied into the private PCM ring. The front end can
submit several periods before receiving a reply. Using the most recent
submission as the reference could associate feedback with a future tone.
Instead, keep the squared amplitudes at 800 and 1,200 Hz with the slot.
Accept them only after the matching DSP completion. Sample the period
ending 40 ms into each fixed tone, away from both ramps.

For the selected pitch, let P be squared peak PCM amplitude and V and I
the corresponding squared peak feedback amplitudes. Compare 96² × V
with 50² × P through 70² × P and 96² × I with 35² × P through 55² × P.
This retains the original provisional response limits without raising
the test volume. Keep the relative polarity, V/I ratio, spectral
concentration and opposite-side checks. These bounds apply to the two
bench tones on this tablet. They do not describe arbitrary program audio.

The timing check previously looked for two adjacent matching windows.
It now also checks the steady center of the 80 ms reference after the
drive measurement arrives and rejects matching windows starting outside
the pulse. With filtered stereo right and seven writes outstanding,
an additional 20 ms advance passed 4 of 120 alignments at each period
size, down from 112. An additional 20 ms delay passed none, down from
113. In a separate sweep, all modeled offsets from −10 through +8 ms
passed in 1 ms steps. At +9 ms only 111 of 120 passed. Tightening the
timing check can stop a healthy stream if callback timing shifts.
Independent DSP timestamps and physical stop timing remain open.

#### Simultaneous stereo through the speaker EQ

On viwatch1219-cut, played 800 Hz on the left and 1,200 Hz on the
right together, then exchanged pitches. Both pulses lasted 240 ms.
Each side used the same 96-count source peak as the isolated test.
The [in-memory analyzer](build-validation.md#simultaneous-stereo-measurement)
used the actual filtered PCM for each 10 ms window. Each row summarizes
18 steady windows. The last column is the smallest ratio in dB of
the expected pitch to the other pitch across both electrical readings.

| Side | Hz | PCM peak | V peak | I peak | Normalized V | Normalized I | V vs I | Minimum separation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Left | 800 | 34.029 | 21.155 | 16.072 | 59.680 | 45.342 | −11.060° | 25.382 dB |
| Right | 1,200 | 43.636 | 27.087 | 21.784 | 59.592 | 47.925 | −3.240° | 29.650 dB |
| Left | 1,200 | 43.636 | 27.099 | 22.371 | 59.618 | 49.217 | −3.183° | 30.450 dB |
| Right | 800 | 34.029 | 21.245 | 15.630 | 59.934 | 44.094 | −10.605° | 27.724 dB |

All 72 windows passed. Across the eight normalized medians, the largest
difference was 0.054 dB from the isolated EQ check and 0.070 dB from
direct stereo, both rounded up. This supports the electrical channel
map under simultaneous low-level drive. It says little about acoustic
separation, same-pitch substitution, absolute polarity or high levels.

The analyzer rejected six changes per window on copies in RAM. These
were a missing voltage, a missing current, reversed current, exchanged
voltage and current, the opposite speaker's feedback at the other pitch,
and use of the unfiltered 96-count level as the reference. The physical
feedback path stayed intact. The analyzer ran after each pulse. It did
not control playback or exercise the kernel's stop path.

#### Reading stereo feedback on the first advance

The [earlier timing check](#silent-pcm-timing-on-viwatch1219-stall)
found that a full 960-frame read could wait an extra 120 ms. A
userspace rehearsal reads 959 frames first. On subsequent 960-frame
reads it skips the one frame carried over from the preceding block.
Each frame holds eight bytes. The first 3,840 bytes contain the left
speaker's 960 voltage and current pairs. The remaining 3,832 bytes
contain 958 right pairs. Use the same 958 samples on each side, with
no padding. Compare samples 798–877 and 878–957 against the steady
filtered test pitches. This alignment assumes the [observed planar
layout](#simultaneous-stereo-through-the-speaker-eq) and a continuous
sequence of complete DSP replies.

In a [synthetic timing sweep](build-validation.md#stereo-stop-rehearsal),
442 of 76,800 persistent current losses needed one more block to
detect, compared with 6,676 when reading only 920 fresh frames.
The longest modeled interval from loss to detection fell from 131 to
121.25 ms. This calculation assumes a steady tone and exactly periodic
delivery. It excludes transport delay, scheduling, Stop and amplifier
response. Brief faults outside the two windows can escape detection.
This is a diagnostic for known tones only.

#### What ordinary playback can tell us about feedback

The [two listening excerpts](#factory-speaker-curve-and-kick-timing)
make poor left/right tests. The narration had identical samples on
both sides. After the fixed EQ, the DJ excerpt's left-minus-right
RMS was 26.53 dB below its left-plus-right RMS. An [offline
experiment](build-validation.md#speech-and-music-feedback-simulation)
used these playback samples with **synthetic** voltage and current.
Across nine combinations of delay and level, exchanging the two
feedback pairs still passed 32,109 of 32,135 previously matching
single-speaker windows from the two original excerpts.

The revised check asks separately whether each driven speaker has a
response and whether the stereo difference can establish the mapping.
For the latter, compare half the left-minus-right playback to half
the difference of the two voltage readings and of the two current
readings. Require a match on both speakers and the difference. If
neither assignment or both assignments fit, leave the order unknown.

| Playback at original level, 6.5 ms modeled delay | Stereo windows | Order identified | Reversed pairs identified |
| --- | ---: | ---: | ---: |
| Narration | 1,125 | 0 | 0 |
| DJ excerpt | 1,597 | 60 | 60 |
| Narration left, DJ right | 1,125 | 781 | 781 |

These are overlapping 40 ms windows, not independent trials.
The remaining windows gave no verdict on order. An exact replay of
an earlier pair or an exchange of voltage and current can also pass
the individual response comparison. Keep the separate freshness,
format and isolated side checks. A weak or shared signal cannot
establish wiring and should not change speaker routing. No tablet
measurements, playback changes or protection settings resulted
from this experiment.

#### Partial repeats in otherwise fresh feedback

The [speech and music comparison](#what-ordinary-playback-can-tell-us-about-feedback)
matched 458 windows using feedback from 120 ms earlier. The diagnostic
driver already checks for an exact repeat of a **whole** 960-sample
lane. A repeated 320-sample section can pass that check if the rest
of the block is fresh.

An [offline driver experiment](build-validation.md#partial-feedback-replay)
checks each lane in six 160-sample sections. A 40 ms repeat at the
same offset in a previous block always covers at least one whole
20 ms section, including across the ring boundary. Check for a flat
section or a constant difference from the corresponding section of
any of the previous four blocks. Subtract signed readings in a wider
integer. This catches a constant shift in the DC offset. It uses the
existing history and still needs a completed 120 ms block.

This caught the constructed partial repeats. Alternating the offset
between zero and one count defeated the comparison. Perfectly periodic
input can also trigger it during healthy playback. The check assumes
the same sample positions within the blocks. It cannot establish that
the DSP's internal temperature or excursion estimates are fresh. The
driver candidate remains private and has not run on the tablet.

#### Userspace stereo stop on viwatch1219-cut

**December 19, same diagnostic boot.** Played the first simultaneous
stereo pattern, prefiltered through the speaker EQ, twice via native
stereo ALSA. Each run verified eight quiet feedback blocks before
allowing the pulse. The physical feedback path stayed connected.
Both pairs passed the two-window check on the tenth read. Zeroed
only the selected current lane in a copy in RAM, repeated the check
and issued `snd_pcm_drop` on rejection. In both cases only the selected
side failed. Playback had advanced 14 periods into the pulse with
seven more 10 ms periods submitted according to the PCM pointer.

| Simulated missing current | Final read interval | Read to Stop request | Stop call | Left / right stopped reads after request |
| --- | ---: | ---: | ---: | ---: |
| Left | 119.970 ms | 0.642 ms | 0.079 ms | 1.173 / 4.113 ms |
| Right | 119.875 ms | 0.572 ms | 0.055 ms | 1.128 / 4.029 ms |

Both amps changed from `2f 00` to `00 00` in the [volatile status
registers](#amplifier-status-during-silent-watchdog-stops). Each still
read stopped after 200 ms with the playback handle open. Reads were
sequential. The times do not measure acoustic decay, terminal power
or the interval from physical feedback loss. Waiting for the next
feedback block can dominate the time to respond. This [userspace
test](build-validation.md#native-stereo-stop-checks) did not arm
the kernel watchdog or enable temperature or excursion protection.

#### Shorter feedback reads

The private stereo topology specifies 8 kHz and two packed channels
for feedback. Its period and buffer limits are zero. The earlier
diagnostic driver required 7,680 bytes per reply and a 480-frame step.
Changing just the userspace read size still leaves the DSP request
at 960 frames. A private experiment requests 160 frames (1,280 bytes)
and changes both size steps only for that capture endpoint. It keeps
480 ms of history in 24 blocks and allows 360 ms for the first reply.
Subsequent replies must arrive before three more periods elapse.

In a [paired host simulation](build-validation.md#shorter-feedback-reads),
the median time to detect one input falling to noise during a steady
tone fell from 98 to 29 ms. The longest delay fell from 158.625 to
39.375 ms. An exact loop of previously received data took
up to 39.875 ms. A 20 ms delay can still deliver samples the receiver
has never seen, and small changes can disguise a repeat. These times
exclude scheduling and amplifier shutdown.

In [three ARM64 VM boots](build-validation.md#december-20-2026-fast-feedback-vm),
the 60 ms timeout completed the simulated stop 64–68 ms after the
last good block. A bad next block produced one ALSA XRUN and one
mock stop within 20–24 ms of the **previous good block**. The
[tablet stop checks](#userspace-stereo-stop-on-viwatch1219-cut) timed
amplifier reads from the **Stop request** on the older kernel.
These measurements cannot be combined into an end-to-end time.
In [four VM boots of the full diagnostic kernel](build-validation.md#december-20-2026-full-20-ms-diagnostic-kernel)
the same simulated loss of updates took 68–76 ms and a bad next
block took 24–36 ms. The 60 ms threshold schedules work and does
not bound when it finishes.
The [tablet trial](#twenty-millisecond-feedback-on-vi201220) measured
delivery during digital silence.

**Small changes to stale readings.** A separate [offline comparison](build-validation.md#replays-with-small-sample-changes)
subtracted each of the previous 24 blocks from the latest one, one
input at a time. A constant difference identifies a repeat even if
the DC offset changes. Allowing the difference to span two counts
also caught every tested replay with ±1 count of added noise. This
rejected 265 additional healthy blocks with periodic synthetic noise.
With independently varying noise, neither rule rejected a healthy
block in the model. Both missed many replays with ±2 counts of noise.

Keep the wider comparison observational because of the false positives
with periodic signals.

#### Alternating one-count repeats

The [offline follow-up](build-validation.md#alternating-repeat-tests)
checked even and odd samples separately. Each group must have a
constant difference from the corresponding older samples, and the
two differences must agree to within one count. This caught all
26,424 alternating replays in the speech and music model without
rejecting any additional unmodified blocks. A general two-count
tolerance rejected 10,604 of 27,504 unmodified blocks in a new
two-level noise model.

The narrower rule still missed most replays with irregular one-count
noise. It also retained the original false alarms on periodic signals.
There is no evidence yet that the tablet produces the alternating
fault. Keep the proposed rule offline.

#### Twenty millisecond feedback on vi201220

**December 20, one [diagnostic boot](build-validation.md#december-20-2026-full-20-ms-diagnostic-kernel).**
The tablet stayed on external power at the login screen. Each test
started 48 kHz stereo digital silence before opening the two packed
8 kHz feedback channels. The watchdog stayed off. Direct ALSA playback
offered two and four channels and excluded three. The installed
four-slot desktop EQ stayed in place.

| Attempt | What happened |
| --- | --- |
| First open after boot | Capture stopped on the first reply, 24 ms after queuing. The payload was 56 bytes, with 1,280 bytes of data, zero status and matching endpoint, token, returned mapping and address. Zero periods passed. |
| Read-only view of the eight feedback slots | All eight changed. The driver accepted nine periods with no validation error. The observer left data unread and ALSA reported an overrun at about 186 ms. Slots had begun wrapping, so the final values cannot reconstruct the failed first open. |
| Normal reads with synchronous register checks | After 11 reads the sampler hit its 60 ms deadline while checking registers. The elapsed interval was 73.08 ms. The driver accepted 14 periods without error. |
| Normal reads with register checks on a separate thread | The driver accepted 250 consecutive periods with no error. Both active SoundWire ports had Offset2 zero and TOP_CFG1 read back as 3. |

The final run's first read took 19.888 ms. The next 249 intervals
averaged **20.002 ms** with a median of 20.130 ms and a range of
18.927–21.198 ms. These are userspace read times. The ALSA pointer
reports one frame short, so the reader took 159 frames once and
160 thereafter. The 39,999 frames yielded 249 complete blocks for
the offline comparison. The smallest difference spans against up
to 24 previous blocks were 7, 8, 8 and 8 counts in left voltage,
left current, right voltage and right current order. No comparison
met the two-count near-repeat rule.

**Startup remains unresolved.** A fresh capture has no history to
repeat. The logged mapping comparison checks the reply against the
saved handle. It does not report whether that handle still matches
the live graph. [Synthetic first replies](build-validation.md#vi201220-startup-diagnostics)
showed that several failures can produce the same log. Keep the
first-block check intact. Distinguish the failed condition on the
next cold start before relying on this path for playback.

Following the [request from allocation to completion](build-validation.md#first-feedback-request-and-buffer-reuse)
narrowed the possibilities. History allocation failure prevents
opening capture. A mapping change or wrong slot size already present
at submission prevents sending the request. A later change can still
match the log. With the normal fixed buffer, mapping and descriptors
intact, a flat input reproduced the rejection. The log cannot tell
whether the DSP supplied a constant or left an initially empty input
untouched.

The same replay found a separate blind spot on reuse. A slot holding
old, varying data can pass the first check because there is no history
yet. An offline variant compares the first reply with the slot contents
before submission and reports which inputs stayed unchanged, were
constant, were zero or changed in just one half. This does not prove
the DSP wrote the entire block. A genuinely quiet input may also
remain constant. No readings from the failed open were available.

All four attempts restored the five sensing routes and two switches.
All PCMs closed, SoundWire suspended and the complete mixer and EQ
hashes matched the original values. This establishes sustained
20 ms delivery on one run. It leaves startup reliability, behavior
under speaker load and physical protection unverified.

#### Checking for copied inputs before playback

An input can change on every sample yet still be a copy of a
different input. The vi201220 validator compares each input with
its own history. In [host tests](build-validation.md#copied-speaker-feedback-during-startup)
it admitted the first diagnostic tone even when a second input
supplied the entire quiet history of the first. An experimental
check requires 36 consecutive quiet blocks free of likely copies
before that tone. It considers either polarity, constant bias and
one count of variation. The test still cannot prove the signals
come from the correct physical sensors.

**December 20, same vi201220 boot, one more silent run.** The
driver and watchdog settings stayed unchanged. The first read took
20.029 ms. The next 249 intervals averaged 20.001 ms, with a median
of 20.013 ms and a range of 19.165–21.188 ms. The kernel accepted
at least 250 periods without an audio error.

After Stop, an observer on the tablet compared 249 complete blocks
in RAM. Minimum spans of the sample sums or differences were eight
counts between simultaneous inputs, seven against each input's own
history and seven against other inputs' histories. None reached
the two-count threshold. The first 36 blocks qualified and the
sequence continued through all 249. The observer discarded the
samples. All five routes, both switches and the full mixer were
restored. All streams closed and SoundWire suspended.

This was a warm start with digital silence. The new comparison
ran after capture, outside the kernel. It cannot explain the first
rejection after boot or establish that a powered speaker will stop
when feedback fails.

#### Speaker channel identities

The two-speaker ASUS driver data (`0x08000020`, parameter `0x08000021`,
keys `0x01000006=1` and `0x01000010=2`) and the codec's SoundWire ID
decoder agree on the following first-bus order. The four-channel entry
starts with the same two records. The [Linux board description](../kernel/dts/x1p42100-asus-proart-pz13.dts#L1601-L1635)
supplies the side labels. The merge1219 mixer listing confirmed the RX
selectors and both amps were attached.

| ASUS route | Windows codec ID | SoundWire unique ID | Linux route |
| --- | --- | --- | --- |
| `0x80000` | `0x03010005` | 0 | RX0 → SPK1 → SpkrLeft |
| `0x80001` | `0x03010006` | 1 | RX1 → SPK2 → SpkrRight |

**Physical playback on merge1219, December 19.** The listener faced
the screen with the keyboard at the bottom. Two chirp trials were
inconclusive. With the channel order hidden, the listener compared
two identical 2.5-second broadband bursts at each edge. The first
burst (FR only) was louder at the left edge and the second (FL only)
was louder at the right. Regenerating the stereo signal confirmed
identical samples with peak 877 in signed 16-bit PCM and zeros on
the opposite channel. This suggested reversed playback. In a centered
cross-check, the isolated spoken numbers used FL, FR, FR, FL in that
order. The listener reported left, right, left, right. This fits each
possible mapping twice.

With one tone per prompt, the listener identified FR (860 Hz) as
right and both FL tones (860 Hz and 2400 Hz) as left. The first FL
response was initially unclear and confirmed after the second FL tone.
Each tone lasted 1.2 seconds with a peak of 900 in signed 16-bit PCM
and zeros on the opposite channel. This supports keeping the installed
map. All four software gains were equal, both PA controls stayed at
−6 dB and both VISENSE switches stayed off.

In an isolated PipeWire null sink, the installed `FL AUX0 FR AUX1`
map sent FL to PCM slot 0 and FR to slot 2. The candidate
`FR AUX0 FL AUX1` map exchanged those slots. Both maps sent mono equally
to 0 and 2 with silent auxiliary slots. The swap was tested only on
the null sink. No installed routing or device-tree labels changed.

The [ASUS service manual, page 54](https://dlcdnets.asus.com/pub/ASUS/nb/HT5306QA/E24014_HT5306QA_SM_WEB.pdf#page=54)
shows two speakers on a common harness without amplifier IDs. The
order of the feedback pairs and Windows calibration records still
needs independent per-amp verification.

#### Amplifier feedback channel checks

On merge1219 both SoundWire devices reported `Attached` and bound to
`wsa884x-codec`. Their live device-tree links matched the two unique IDs
above. Each reported `sink_ports=0x3f` and `source_ports=0x0`. The WSA
macro advertised feedback, but neither amplifier exposed a VI capture
DAI. Both installed topology copies lacked SP and SP_VI. No live VI
samples were available. The following is the expected route to test.
The later [two-pitch comparison](#feedback-channel-order-on-vicfg1219)
supports the side order in the bypass capture. The [vitop1219
results](#feedback-transport-on-vitop1219) support the V and I labels
below with active Offset2 zero and TOP_CFG1 set to 3.

| Amp ID and board label | SoundWire slave → master | WSA mixer → TX paths | ASUS packed word → VI labels |
| --- | --- | --- | --- |
| 0, SpkrLeft | 5 → 10 | VI_1 → TX0, TX1 | 0 → V1, I1 |
| 1, SpkrRight | 5 → 11 | VI_2 → TX2, TX3 | 1 → V2, I2 |

The [codec's fifth port](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/wsa884x.c#L780-L787)
indexes the fifth entry of each live port map. The [WSA macro](https://github.com/torvalds/linux/blob/master/sound/soc/codecs/lpass-wsa-macro.c#L1437-L1449)
enables two TX paths per mixer. Neither check observes which amp
actually feeds each DMA word. The [controller](https://github.com/torvalds/linux/blob/master/drivers/soundwire/qcom.c#L1375-L1409)
has nine output and four input ports and registered SDW Pin0 through
Pin12. DAI indices and physical port numbers are separate. In the
[v6 series](https://kernelthread.org/t/20261216080323.19893-1-srinivas.kandagatla%40oss.qualcomm.com)
the X1E T14s example (patch 25) uses capture DAIs 10 and 11 and its
two port maps match this board. Pin 13 in the Mahua example (patch 24)
does not exist here.

The firmware splits each 32-bit input word into low then high 16-bit
samples. For the ASUS two-speaker [channel map](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1367-L1398)
the four entries dispatch to successive voltage and current slots.
An offline model checked distinct markers, reversed words, swapped
halves and a silent second pair. The firmware's special pair validation
at map setup applies to a count of two entries. Its later count and
length checks cannot distinguish permutations of four entries.

An isolated C test of the v6 format override and map loop (patches
18 and 11) produced the following results with a zeroed packet.

| Supplied channels | Declared entries | Result |
| --- | ---: | --- |
| Two populated channels, either order | 4 | 1, 2, 3, 4 in both cases |
| Four populated channels | 8 | 1 through 8 |
| Two requested, only one populated | 4 | 1, 2, 0, 0 |

The override changes rate and sample width while retaining the supplied
channel count. The desktop sink has four playback slots. Verify that
the VI source gets two populated 32-bit words at 8 kHz independently
of playback width. Check the physical identities separately before
assigning calibration. On an instrumented load, drive each path alone
and correlate both V and I with that amplifier's measured output,
including polarity, then repeat after reopen and resume. No physical
fault or calibration was attempted.

#### Speaker feedback on vi1219

On December 19 the [private diagnostic kernel](build-validation.md#december-19-2026-speaker-feedback-diagnostic)
booted on the PZ13. The separate capture backend used one controller DAI
to allocate both mapped return ports. Both WSA884x devices advertised
`source_ports=0x10` and `sink_ports=0x2f`. On two independent opens the
kernel reported slave 0 port 5 to master 10, slave 1 port 5 to master
11 and successful master setup. MultiMedia3 delivered two S32_LE words
per frame at 8 kHz. MultiMedia4 stayed closed. The stream went through
the AudioReach PCM capture chain. Bit preservation through its format
conversion has not been established.

The first test drove left at 810 Hz then right at 1,130 Hz, with the
opposite input silent. All four signed 16-bit halves reached the numeric
limit. The search for the strongest 1,130 Hz window picked an interval
starting before the right tone. The second test reversed the order and
used fixed 400 ms windows within each 800 ms tone and the surrounding
silent intervals. Playback peaked at 900 of 32,768 input counts. Only
measurements were retained.

| Reverse test window | Word 0 standard deviation | Word 1 standard deviation |
| --- | ---: | ---: |
| Silence, 1.5–1.9 s | 27,424 | 27,404 |
| Right, 2.4–2.8 s | 27,407 | 27,092 |
| Silence, 3.3–3.7 s | 27,438 | 27,401 |
| Left, 4.0–4.4 s | 27,171 | 27,421 |
| Silence, 5.1–5.5 s | 27,424 | 27,422 |

Values average the two half-word standard deviations in sample counts.
Relative to the mean of the flanking quiet windows, the left stimulus
changed word 0 by −0.95% and word 1 by +0.03%. The right stimulus
changed word 0 by −0.09% and word 1 by −1.13%. This supports the
expected ordering, with no reliable separation of voltage from current.
During initial playback silence 1,692–1,708 of 3,200 samples per half
were at either numeric limit. In both tone windows all four halves
peaked at 1,730 Hz on a 10 Hz search grid. Neither requested frequency
stood out reliably from adjacent bins. These are digital capture
observations. They do not establish acoustic clipping or speaker damage.

Before calibration, compare the packed samples at the WSA TX endpoint
with those after PCM conversion and verify the SoundWire framing and
decimation. Both runs restored the five temporary sensing and routing
controls. PA remained 2 on each side and WSA RX0/RX1 remained 81.
All PCM devices closed and the kernel taint stayed zero. No microphone,
calibration, feedback interruption or active protection test was run.

#### Active SoundWire and DSP conversion on vi1219

A third open on the same boot captured 64,000 frames in memory. The
controller reported bank 0 and frame control `0x0f` before and after
each register scan. These values held with feedback alone and with
48 kHz playback running alongside it.

| Return path | Master control | Slave DP5 mask | Interval | Offset 1 | Block packing |
| --- | --- | --- | ---: | ---: | ---: |
| Slave 0 → master 10 | `0x03ff060f` | `0x03` | 16 | 6 | 1 |
| Slave 1 → master 11 | `0x03ff0d0f` | `0x03` | 16 | 13 | 1 |

Both ends showed mask 3, sample control 15 and matching first offsets.
The master carries the device tree's `0xff` second offset. Linux skips
the second offset on simple slave ports. Master HCTRL read zero where
`drivers/soundwire/qcom.c` requests the default `0xf0`. Playback ports
1–6 also read zero, while port 7 read its configured `0x88`. Whether
the simple ports implement this field remains open. The WSA regmap
reported `0x10` on TX0–3, consistent with enabled 8 kHz paths out of
reset. Regmap may return cached values. None of these checks measures
the actual PDM data or the decimator output.

**Windows port tables.** In the installed codec driver copy
(1.0.4166.1200), two paths for controller indices 2 and 3 read a
selector at device context offset `0x0c`. Value 5 selects RVA
`0x15b70` and value 4 selects RVA `0x15c60`. Both index 16-byte
records by port number, starting at zero.

Compared the checked vitime1219 DTB with both tables. For selector
5 all 13 ports matched in sample interval, both offsets, HSTART,
HSTOP, word length, block packing, block group count and lane
control, including matching sentinels. Selector 4 matched 76 of
117 fields and no complete row. Its ports 10 and 11 refer to slave
port 4 with first offsets 7 and 10. Selector 5 uses slave port 5,
mask 3 and offsets 6 and 13, as observed on Linux.

**Which table matches this board?** Both attached devices reported
`sdw:m0217p0204v02c00` on vitime1219, with unique IDs 0 and 1.
On the fresh-device path with the field at offset `0x28` clear,
the Windows driver checks two six-byte masks in order (RVAs
`0x31348` and `0x3144c`). Each required bit must be present. Both
IDs miss the first mask and match the second. That branch loads
the selector 5 literal at RVA `0x31900` and stores it at device
context offset `0x0c`. The first branch would store 4.

An offline replay of the masks and table lookup for both IDs gave
selector 5. Synthetic parts `0x0202`, `0x0206` and `0x0200` checked
the alternate branch, first-match precedence and neither match.
This predicts the driver choice on that path. The [active offset
test](#feedback-transport-on-vitop1219) later showed why copying the
static table to the enabled master ports corrupts the readings on Linux.
Actual Windows PZ13 register writes remain unobserved.

Selector 5 also lists **row** 14 for slave port 6 with interval
code 799 and offset 25. The [driver replay](#one-master-port-for-two-supply-feeds)
shows why this does not require a fourteenth master port.

**Factory sensing gain selection.** The same codec binary maps
`0x40000005` to a dispatch table at RVA `0x57920`. The entry at
offset `0x28` points to `0x32be0`. Operation 1 reaches `0x32688`
with enable set. The path uses a value loaded from record `0x33`
(see `0x35090`–`0x350bc`) and a second index from RVA `0x560cc`.
The table below gives the register bytes from that path. The column
labels are raw record values. They are not measured gains.

| Register and second index | 27 | 30 | 33 | 36 | 42 |
| --- | --- | --- | --- | --- | --- |
| ISENSE2, 4 or 6 | `27` | `27` | `27` | `07` | skip |
| ISENSE2, 8 | `67` | `67` | `47` | `47` | skip |
| ISENSE2, 32 | `67` | `67` | `67` | `67` | skip |
| VSENSE1 after successful current setup or skip | `47` | `47` | `67` | `67` | `87` |

An offline check decoded the halfword table offsets and immediate
values for both register calls (`0x3021` and `0x3020`, bytes in hex).
The Linux speaker branch gives `27` and `87` respectively if the
lower five bits retain their defaults. At 42 the Windows path skips
the current gain write. Its prior value matters. The [two-route
and four-route records](#windows-speaker-gain-and-boost-requests)
supply 42 and 27 respectively. The supplied endpoint selects 42 in
replay. Initial hardware values remain unknown. This is separate
from the SoC feedback configuration. Leave both amplifier settings
unchanged.

In the 0.3–0.7 s window before playback, both words were constant
`0x80008000`. The first register scan delayed playback by 725 ms.
The 2.5–2.9 s window fell within digital silence before the first
tone. Discard the nominal tone labels for this run. The earlier
fixed-window comparison remains the channel-order evidence.

| During digital silence, 3,200 samples per word | Word 0 | Word 1 |
| --- | ---: | ---: |
| Both signed halves at opposite limits | 1,692 | 1,686 |
| Whole signed 32-bit word at either limit | 0 | 0 |
| Cosine similarity of low and high halves | −0.99996 | −0.99996 |
| Standard deviation of low half, counts | 27,421 | 27,413 |
| Standard deviation of sum of halves, counts | 189 | 189 |

Both halves of both words peaked at 1,730 Hz on the 10 Hz grid
before the first stimulus. Ordinary final Q31 clipping alone cannot
produce these pairs. The endpoints `0x80000000` and `0x7fffffff`
have signed low halves of 0 and −1. A simple left shift from 16-bit
PCM would also leave the low half zero.

The boot topology connects WSA DMA TX0 through device logger `0x6191`
and stream logger `0x6020` to the media format converter, PCM converter,
PCM encoder and shared-memory reader. Both loggers precede conversion.
The kernel requests two 32-bit channels at 8 kHz on both sides. The
PCM converter and encoder request interleaved little-endian Q31.
Matching format requests cannot prove that each packed word survives.
The device logger uses code `0x19ab`, absent from the public
[AudioReach logging API](https://github.com/AudioReach/audioreach-engine/blob/master/fwk/spf/modules/data_logging/api/data_logging_api.h#L56-L105).
The stream logger uses the listed `0x19af`. Neither supplied samples
to the host in this test.

All five temporary routes returned to off, speaker controls matched
their initial values, all four PCMs closed and SoundWire suspended
again. Keep calibration and active protection disabled.

#### Bypassing conversion on the speaker feedback stream

The running card exposes the five stream 2 widgets in ASoC debugfs.
There is no verified host reader for simultaneous pre-conversion
logger samples on this boot. For a separate comparison, a temporary
topology connects the stream logger directly to the
[shared-memory reader](https://github.com/AudioReach/audioreach-engine/blob/master/fwk/api/modules/rd_sh_mem_ep_api.h).
This removes instances `0x6021`–`0x6023` and connects `0x6020` to
`0x6024` in both the DSP graph and ALSA routes. It leaves the device
logger, playback and microphone paths intact.

The tablet decoded the candidate in RAM with `alsatplg`. The manifest
and physical counts agree at 39 widgets and 45 routes. The other
stream widgets and routes matched the original byte for byte. This
verifies the file structure only. Before capture, check that stream 2
contains just the logger and reader and that the reader names the
logger as its input.

Compare opposite-limit counts and the sum of each pair of signed
halves during digital silence. Those statistics survive a permutation
of whole words. Confirm the channel layout separately before interpreting
spectra. The analysis recovered distinct synthetic tones under both
interleaved and per-period planar layouts. If the same anomaly persists,
the three removed modules are unnecessary to reproduce it. A different
result needs a controlled repeat or a simultaneous tap to separate
conversion from boot, stream ordering and buffer layout effects.

#### WSA feedback startup order

The first three vi1219 captures started the feedback PCM before
playback. The [Qualcomm v6 SoundWire helper, patch 4](https://kernelthread.org/t/20261216080323.19893-1-srinivas.kandagatla%40oss.qualcomm.com)
prepares and enables the playback stream first on a bidirectional
playback link, then handles the opposite direction. There is also a
separate timing difference at the WSA macro. In the
[downstream playback unmute callback](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/lpass-cdc/lpass-cdc-wsa-macro.c#L929-L950)
the driver requests amplifier power, unmutes playback and queues work
with a 5 ms delay. The [feedback worker](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/lpass-cdc/lpass-cdc-wsa-macro.c#L1133-L1233)
waits another 5–5.5 ms and inserts 1–1.5 ms waits after asserting
reset and after enabling clocks for each pair. The pinned Linux
`wsa_macro_enable_vi_feedback()` handles capture power-up directly
and `wsa_macro_enable_disable_vi_sense()` has neither wait.

The PZ13's idle register cache showed `0x02` in TX0–3
`SPKR_PROT_PATH_CFG0` at offsets `0x248`, `0x268`, `0x288` and
`0x2a8`. The [downstream defaults](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/lpass-cdc/lpass-cdc-regmap.c#L604-L611)
also start at `0x02`, then [initialization](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/lpass-cdc/lpass-cdc-wsa-macro.c#L3394-L3410)
sets bit 0 on each path, giving `0x03`. These are SoC feedback
registers. The downstream source is for a different device. It does
not establish the bit's function or the setting ASUS uses on Windows.

The related WSA2 driver also [sets bit 0 on all four paths at initialization](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/lpass-cdc/lpass-cdc-wsa2-macro.c#L3505-L3508).
Its [unmute callback](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/lpass-cdc/lpass-cdc-wsa2-macro.c#L951-L973)
clears both low bits before enabling the decimator for the separate
`AIF1_PCM_PB` interface. The ordinary playback branch enables the
decimator without that write. Selecting PCM for a host capture file
does not establish that the PZ13 uses this playback interface. Keep
CFG0 fixed during the timing comparison.

**Factory DMA channel selection.** In the HT5306 speaker subgraph
`0xb0000001`, tag `0x04010005` has two 8 kHz, 32-bit options for
instance `0x411b`. Parameter `0x08001063` selects interface type 2,
index 1 and active mask `0x03` for two words or `0x0f` for four.
The diagnostic topology sets type 2 and index 1. An offline C check
ran the build's `audioreach_set_default_channel_mapping()` and the
mask loop from `audioreach_codec_dma_set_media_format()` on a map
initially filled with `0xff`. Four channels followed by two gave
the same two masks in that order, `0x0f` then `0x03`. The diagnostic
backend requests two. This checks the Linux request against an
available ASUS profile. It cannot identify the active Windows profile,
the SoundWire bit order or the source of the opposite limits.

**Playback first, original graph.** At 19,372 s uptime on the same
vi1219 boot, seven seconds of digital silence bracketed a five-second
feedback capture. Playback was running before, during and after
capture. The microphone stayed closed. TX0–3 control values changed
from `0x20` to `0x10` and back to `0x20`. All four configuration
values stayed at `0x02`.

| 400 ms digital silence window | Feedback first | Playback first |
| --- | ---: | ---: |
| Word 0, halves at opposite limits out of 3,200 | 1,692 | 1,688 |
| Word 1, halves at opposite limits out of 3,200 | 1,686 | 1,676 |
| Whole words at Q31 limits out of 6,400 | 0 | 0 |
| Word 0 / 1 peak on a 10 Hz grid, interleaved | 1,730 / 1,730 Hz | 1,730 / 1,740 Hz |

At 2.5–2.9 s into the playback-first capture, the cosine similarity
was −0.999955 for both pairs. The fraction at opposite limits stayed
between 52.56% and 52.88% across five windows, including the first
at 0.3 s. Reversing the order of the PCM opens did not clear the
anomaly. This comparison does not isolate boot age, the downstream
per-pair reset delays or bit 0. All five routes returned to off.
The original speaker controls matched, the four PCMs closed and
SoundWire returned to runtime suspend. No samples were retained.

#### Feedback control identity on the bypass boot

On the second vi1219 boot, `amixer -c0` reported numeric IDs one
higher than `hw:0` for the five feedback controls. The initial probe
used the former IDs on the latter interface. It addressed both CPS
switches, VI mixer 2, the EC0 mux and the idle MultiMedia4 route.
The route check stopped the probe before playback or capture. Rollback
left the previously enabled MultiMedia4 route off. Restoring that
route by name returned it to `on,off`. Both CPS switches and VI mixers
were off, EC0 was zero and all PCMs were closed. In vi1219 the
WSA884x CPS setter only updates a software port flag. The playback
`hw_params` callback consumes that flag when opening the ports.

Use the same hardware interface for reads and writes. Address each
control by its exact mixer name and index. Check the complete mixer
before playback for changes outside the five intended routes, then
compare it with the original snapshot after rollback. The microphone
route can be enabled at idle while its PCM remains closed.

#### Playback first with the converters bypassed

The second vi1219 boot exposed just the logger and shared-memory
reader on stream 2. After fixing the probe, the same seven seconds
of digital silence bracketed five seconds of feedback. The two slave
ports and master opened successfully. TX0–3 started at `0x04` on
this first open, read `0x10` during capture and ended at `0x20`.
All four CFG0 values stayed at `0x02`.

| At 2.5–2.9 s into capture | Original graph | Bypass |
| --- | ---: | ---: |
| Opposite limits within one word, out of 6,400 | 3,364 | 3,392 |
| Fraction across five 400 ms windows | 52.56–52.88% | 52.81–53.22% |
| Whole words at Q31 limits | 0 | 0 |
| Cosine similarity of the two signed halves | −0.999955 | −0.999956 |
| Standard deviation of their sum, counts | ~189 | 188.94 |

The media format converter, PCM converter and encoder are unnecessary
to reproduce the opposite limits. This result neither locates the fault
nor establishes bit preservation through those modules. Boot age and
initial TX reset state differed. These are feedback readings during
silence and cannot demonstrate audible clipping.

The bypass peak was 3,460 Hz when reading alternate words as separate
channels and 1,730 Hz when reading two consecutive 960-word planes per
period. In the first half of each of 39 full periods, the low-half
cosines at word lags 1, 2 and 960 were 0.195, −0.892 and −0.017.
Synthetic clipped 1,730 Hz data stored in planes reproduced the first
two values within 0.002. Taking every other sample from a plane while
assuming an unchanged sample rate doubles the apparent frequency.
This is a plausible layout change. It cannot explain the opposite
limits within a single word.

Check the [reader's media format event](https://github.com/AudioReach/audioreach-engine/blob/master/fwk/api/modules/rd_sh_mem_ep_api.h#L258-L266)
(`0x06001000`) and confirm layout with an independent channel marker.
The pinned driver advertises interleaving to ALSA and does not register
that event. A default or invalid [PCM interleaving field](https://github.com/AudioReach/audioreach-engine/blob/master/fwk/api/modules/media_fmt_api_basic.h#L621-L634)
alone cannot settle the layout. For the opposite limits, isolate the
WSA decimator reset and clock delays before touching any other setting.

The five named routes were the only mixer differences before playback.
The full mixer snapshot matched after restoration. All four PCMs closed,
the microphone stayed idle, SoundWire suspended and kernel taint was
zero. No samples were saved. Calibration and active protection remain
unverified.

An offline timing experiment added a 1–1.5 ms wait after requesting
reset on both paths of a pair and another after requesting both clocks.
Apple Clang 21 compiled the extracted helper with mocked register and
delay calls (`-std=c11 -Wall -Wextra -Werror`). Compilation and all
20 comparisons exited successfully across two pairs, five rate codes
and enable/disable. Register addresses, masks, values and order matched
the original. Only enable requested waits.

The [vitime1219 diagnostic build](build-validation.md#december-19-2026-feedback-timing-diagnostic)
samples a root-only switch once per feedback activation so both pairs
use the same timing. The default is off. All 40 mocked comparisons
passed with both switch values.

#### Feedback timing on vitime1219

On one boot each seven-second digital silence interval bracketed
five seconds of 8 kHz feedback with the converters bypassed. Both
amplifier ports and the master reported success each time. SoundWire
suspended between checks.

| Waits | Opposite limits in first 300 ms of delivered data | Across five later 400 ms windows | Fraction in later windows |
| --- | ---: | ---: | ---: |
| Off, first open | 2,533 / 4,800 | 16,898 / 32,000 | 52.81% |
| On | 2,532 / 4,800 | 16,925 / 32,000 | 52.89% |
| Off, reopen | 2,550 / 4,800 | 16,930 / 32,000 | 52.91% |

The first 5 ms already contained 42, 40 and 43 opposite-limit pairs
out of 80. Later windows began at 0.3, 1.8, 2.5, 3.2 and 4.3 s.
At 2.5 s the signed halves had cosine similarity −0.999956 in all
three checks. No whole word hit a Q31 limit in the measured windows.
TX0–3 started at `0x04` on the first open and `0x20` on the others.
Each read `0x10` during capture and `0x20` afterward. CFG0 stayed
at `0x02`. The timing switch read back off, on and off. The time
between physical writes was not measured.

These waits alone did not resolve the fault. Keep the default timing.
The next candidate is the SoC feedback input configuration at CFG0,
holding the port map, playback order and graph constant.
The full mixer matched after each check. All five routes returned to
off, PA stayed at 2 on each side, RX0 and RX1 stayed at 81 and the
microphone stream stayed closed. The final check found all streams
closed, SoundWire suspended, the switch off and kernel taint zero.
No recordings were kept. No speaker calibration or protection was
enabled.

**Offline CFG0 check.** A private prototype changes bit 0 only on
the four SoC feedback inputs for the duration of a two-pair 8 kHz
capture. It requires all four initial CFG0 values to be `0x02`.
A C harness with mocked register access exercised 18 cases including
each read failure, each enable and restore write failure, an unrelated
bit change and a second activation with restoration pending. A failed
restore remained pending and blocked a new activation until a retry
succeeded in the harness. This does not guarantee hardware recovery.

CFG0 is cacheable in this driver. The prototype now compares the
ordinary read with `regmap_read_bypassed()` before the experiment,
after setting bit 0 and after restoring it. A direct read requires
a master clock user and an existing runtime power reference. A
further 26 mock cases covered clock or power unavailability and a
read error or disagreement at each of the twelve direct reads.
The harness checked balanced power references, no writes on failed
preflight and restoration of all four inputs after retry.

The DAPM event caller logs an error without returning it to the
recording application. A successful open alone cannot establish that
the intended change occurred. The offline probe accepted four expected
register snapshots and rejected 96 with a missing, duplicate or wrong
entry. Any live comparison also needs a check for DAPM errors and
restoration on close. No CFG0 experiment ran on vitime1219.

#### Feedback input comparison on vicfg1219

The [vicfg1219 kernel](build-validation.md#december-19-2026-feedback-input-diagnostic)
booted once. All three checks used seven seconds of digital silence
with a five-second feedback capture, playback first, converters
bypassed and no added timing waits. Each open reported success on
both DP5 ports (master 10 and 11) and on the master. The first check
began with TX controls at `0x04`. All four read `0x10` during each
capture and `0x20` after close.

| CFG0 during capture | Opposite limits in first 300 ms | Across the same five later windows | Later fraction |
| --- | ---: | ---: | ---: |
| Off, `0x02` | 2,550 / 4,800 | 16,889 / 32,000 | 52.78% |
| On, `0x03` | 2,529 / 4,800 | 16,896 / 32,000 | 52.80% |
| Off, `0x02` | 2,521 / 4,800 | 16,903 / 32,000 | 52.82% |

During the middle check the driver compared direct reads with cached
values on all four CFG0 registers before setting bit 0, after setting
it and after restoration. The checks completed without a DAPM error.
Each register returned to `0x02`. The off checks used ordinary regmap
readback. In the 2.5–2.9 s window, the cosine of the signed halves
was −0.999955 or −0.999956 for each word with either layout. All three
checks peaked at 1,730 Hz under the planar interpretation and 3,460 Hz
under the interleaved one. No measured whole word reached a Q31 limit.

Changing this bit during capture alone did not correct the readings.
Its enabled fraction was exactly the mean of the two controls. This
does not test setting it at initial power-up. Keep it off.

The complete mixer matched after every check. Both PA controls stayed
at 2 and both RX controls at 81. The five temporary routes and the
test switch ended off. All PCMs closed, SoundWire suspended and kernel
taint was zero. No microphone, tones, calibration, feedback-loss test
or active protection were involved. Only measurements were retained.

#### Feedback channel order on vicfg1219

A fourth open on the same boot tested both pitches on each side at
the same input peak as the earlier reverse test (900 of 32,768).
Each 400 ms tone had 40 ms ramps. The other channel was silent.
The playback stream started first. The test switch remained off and
both DP5 ports and the master reported success. No mic was used.

The two signed halves of each captured word were almost opposites
in silence. Adding them in a wider integer suppressed that component
enough to locate the test tone. This sum is only a channel marker.
It loses the distinction between the halves and cannot measure
impedance, current, voltage or acoustic separation.

The analysis used 200 ms windows centered at 1, 2, 3 and 4 seconds
of captured data. It compared the tone amplitude with the median at
offsets of ±10, ±20 and ±40 Hz and with the mean of the two quiet
windows centered 500 ms before and after each tone. Offline checks
covered both layouts with normal, swapped and absent signals.

| Playback | First block | Second block | Stronger / weaker | Stronger / nearby bins |
| --- | ---: | ---: | ---: | ---: |
| Left, 810 Hz | 142.63 | 3.64 | 39.2× | 19.7× |
| Right, 1,130 Hz | 1.65 | 153.66 | 93.1× | 11.3× |
| Right, 810 Hz | 2.99 | 146.09 | 48.9× | 25.4× |
| Left, 1,130 Hz | 136.01 | 2.47 | 55.1× | 11.9× |

Amplitudes are peak counts at the requested frequency in the sum.
For this converter-bypass graph at 8 kHz, splitting each 1,920-word
period into two consecutive 960-word blocks separated left then right
at both frequencies. The stronger response exceeded its quiet baseline
by at least 37×. Taking alternating words instead gave at most 2.6×
between channels and no consistent side order. Use the block layout
for this capture configuration. Do not generalize to a different
graph, period size or Windows DSP input without repeating the check.

Even during the tones, 817–839 of 1,600 words on the stimulated
side had opposite full-scale halves. No individual voltage or current
assignment, sign, calibration or protection behavior follows from the
channel marker. The next measurement needs an independent reference
for each component before using the data for a protection loop.

The full mixer checksum matched the pre-test value, all four PCMs
closed, SoundWire suspended and kernel taint remained zero. The test
retained only measurements.

#### Feedback polarity and scaling on vicfg1219

**December 19, fifth open on the same boot.** The near inversion comes
mainly from a large oscillation present during digital silence. The
two halves carry it with opposite signs. The wanted tones survive
addition. A single polarity correction cannot turn these samples into
usable voltage and current readings.

**Factory input convention.** Followed the packed-word split and channel
map above into the installed ADSP image using LLVM 21. The dispatch at
`0xb0143988` groups the first and second members of each pair into two
arrays. The input loops around `0xb0128898` and `0xb0125ac0` load signed
halfwords and convert each magnitude with a factor of +2⁻¹⁵ or −2⁻¹⁵
according to its own sign. An offline check covered all 65,536 patterns.
Both conversions preserve the input sign. This establishes the convention
at those DSP inputs. It does not establish physical probe polarity or
which processing branches run on Windows.

For SP_VI instance `0x4121`, the two-speaker tag and default records
matched. The [public thermal fields](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L396-L434)
and [excursion fields](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1042-L1075)
describe different parameter versions. In PZ13 record `0x08001384`,
after the count, each speaker occupies 130 words. Within each entry
word 29 holds the modeled peak drive. The inferred scale factors at
zero-based words 30 and 31 in Q24 reproduce both Q11 fields
in word 6 of each eight-word speaker entry of `0x08001535` after rounding.
Full-scale drive and trace resistance also match across records. Copying
the current public excursion offsets would put the factors two words late.

| Predicted pair | V per normalized unit | A per normalized unit | µV per count | µA per count |
| --- | ---: | ---: | ---: | ---: |
| First, left | 21.80555 | 3.63270 | 665.45 | 110.86 |
| Second, right | 22.11636 | 3.41097 | 674.94 | 104.09 |

These conversions assume the factory gain and input format. The vicfg1219
capture fails a check of those assumptions. The [later comparison](#feedback-transport-on-vitop1219)
supports the scale ratio. Do not use the table for calibration or to
change playback limits.

**Digital silence, 0.1–0.5 s.** Used complete 960-frame planes and a
Hann window for the frequency measurements. The peak is the largest
low-half amplitude on a 1 Hz grid from 1,690 to 1,770 Hz. The two
low halves had a zero-lag correlation of 0.008 across speakers.

| Pair | Peak | Low vs high phase | Opposite limits / 3,200 | Within-pair correlation | Peak reduction in sum vs low |
| --- | ---: | ---: | ---: | ---: | ---: |
| Left | 1,725 Hz | −180.0° | 1,687 | −0.999976 | 87.8 dB |
| Right | 1,735 Hz | 180.0° | 1,686 | −0.999976 | 83.5 dB |

On each side, none of the 1,445 pairs with both magnitudes below
32,000 were exact bitwise complements. Treating the halves directly as
factory V and I would imply 18.24 V and 3.04 A AC RMS on the left and
18.50 V and 2.85 A on the right during digital silence. These are
contradictions, not electrical measurements. Flipping one sign leaves
the magnitudes unchanged. At the peaks the implied impedance magnitudes
would be 6.00 and 6.48 Ω, below even the model's room-temperature coil
resistances of 7.37 and 7.58 Ω.

**Four isolated tones.** Each lasted 720 ms with 40 ms ramps and a peak
of 640 in signed 16-bit PCM. Compared complex amplitudes in 500 ms Hann
windows centered at 1, 2, 3 and 4 seconds, then in each 250 ms half
separately. Phase is low minus high. Nearby noise is the median of
the amplitudes at offsets of ±8, ±16, ±24 and ±32 Hz. Offline checks
included known phase, reversed polarity and exchanged channels.

| Drive | Low / high peak counts | Nearby low / high | Phase | First / second half phase | Sum driven / other side |
| --- | ---: | ---: | ---: | ---: | ---: |
| Left 800 Hz | 105.6 / 13.2 | 41.8 / 42.2 | +52° | −89° / +177° | 114.2 / 1.8 |
| Right 1,200 Hz | 14.2 / 151.4 | 42.9 / 42.8 | +28° | −161° / +18° | 164.0 / 0.4 |
| Right 800 Hz | 97.3 / 10.0 | 43.3 / 40.0 | −134° | −60° / −30° | 90.7 / 1.8 |
| Left 1,200 Hz | 89.2 / 74.9 | 36.2 / 36.7 | −5° | +5° / +28° | 163.9 / 2.0 |

For comparison, a small-signal model using the factory coil and
TX trace resistances, series inductance, parallel L2/R2 branch and
motional impedance predicts V relative to I near −16° and −12°
at 800 Hz, then −6° and −4° at 1,200 Hz for left and right. One
component fell below its nearby median in three tests. The apparent
agreement on the fourth did not repeat across windows.

The different peaks suggest checking each return path before the
packed DMA read. Compare the same silent interval at the sense output
and the WSA decimator output to locate the oscillation. An independent
electrical reference is still needed for terminal polarity and scale.
The test left CFG0 bit 0 clear, restored all five routes and matched the full
mixer checksum. Both port opens succeeded, all PCMs closed, SoundWire
suspended and taint was zero. No microphone or calibration was used.

#### WSA feedback ordering and SoundWire Offset2

**Static comparison, December 19.** The PZ13 Windows codec driver
1.0.4166.1200 has an additional SoC register write after the VI pair
enable sequence. For first use of resources 7–10, the path at RVA
`0x39a60` selects cases 5–8 of `0x390d0`. Decoding the arguments
to the masked write helper at `0x201c8` gave the following results.

| Case | TX controls | Last write, mask `0xff` |
| --- | --- | --- |
| 5 | `0x2244`, `0x2264` | `0x2084 ← 3` |
| 6 | `0x2284`, `0x22a4` | `0x2084 ← 3` |
| 7 | `0x4244`, `0x4264` | `0x4084 ← 3` |
| 8 | `0x4284`, `0x42a4` | `0x4084 ← 3` |

The first eight writes match the pinned Linux sequence for 8 kHz.
Both paths assert reset on each member, select rate 0, enable both
clocks and release both resets. The four disable branches at
`0x39550` assert reset and clear the clocks. Linux lists
`CDC_WSA_TOP_TOP_CFG1` at offset `0x84` with default zero and no
matching ninth write. The earlier CFG0 experiment addressed different
registers. These are static code paths. Actual Windows PZ13 register
values remain unobserved.

On a different board, a [Surface Pro 11 report to linux-sound](https://lore-kernel.gnuweeb.org/linux-sound/CA%2B7Hbh%2B=Fy0-a7P_NeVTQ%2B0Dh6vbW0u2o1jNE0ZTCQry4_Ox8A@mail.gmail.com/T/)
links this write to the V/I order. Its [test record](https://github.com/geocausa/SP11X1e-audio/blob/f85264a0e911f6b3013b2b39cb5a52ec6077db32/docs/findings/2026-08-24-WINDOWS-TOP-CFG1-PHYSICAL-VI-ORDER.md)
warns against also swapping channels in the DSP. An exchange alone
would leave the number of opposite limits unchanged.

Separately, the [Surface Windows trace](https://github.com/geocausa/SP11X1e-audio/blob/f85264a0e911f6b3013b2b39cb5a52ec6077db32/docs/checkpoints/2026-08-20-WINDOWS-ACTIVE-OFFSET2-ORACLE-AND-LINUX-CANDIDATE.md)
distinguishes the active second offset (zero) from the inactive
value (`0xff`). This matters because the PZ13 static table agrees
with Linux but the PZ13 active readback still had `0xff`. The
[Surface comparison](https://github.com/geocausa/SP11X1e-audio/blob/f85264a0e911f6b3013b2b39cb5a52ec6077db32/docs/checkpoints/2026-08-20-POSTPA-OFFSET2-CLEAN-VI.md)
also changed clock sequencing. The following PZ13 test kept clock
sequencing fixed and playback running around feedback capture.

#### Feedback transport on vitop1219

**December 19, one [diagnostic boot](build-validation.md#december-19-2026-feedback-transport-diagnostic).**
The opposite limits tracked the active SoundWire master Offset2 on
ports 10 and 11. TOP_CFG1 controlled the order of the two readings
within each word. No sign correction was needed.

The pinned `qcom_swrm_transport_params` path shifts the table's
second offset into bits 23–16. Channel enable normally preserves that
byte. The simple slave ports skip the second offset in
`sdw_program_slave_port_params`. For this test only, the master on
`6b10000.soundwire` could clear that byte when enabling both channels
on each return port, then restore `0xff` on disable. Active readback
changed from `0x03ff060f` / `0x03ff0d0f` to `0x0300060f` / `0x03000d0f`.
Both banks returned to `0x00ff060f` / `0x00ff0d0f` after the override.
The separate WSA macro switch wrote 3 to offset `0x84` after enabling
the VI pairs and restored zero after capture.

Each run played seven seconds of digital silence around five seconds
of 8 kHz feedback through the converter bypass. Counted opposite signed
16-bit limits in periods 3 through 39 inclusive, starting at period 0.
Each period holds 960 packed words per speaker. The last column gives
the range of standard deviations across the four readings, measured
separately to remove their different DC offsets.

| Run | TOP_CFG1 | Active Offset2 | Opposite limits / 71,040 | SD in counts |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 0 | `0xff` | 37,521 | 27,422–27,424 |
| 2 | 3 | `0xff` | 37,555 | 27,421–27,427 |
| 3 | 0 | `0xff` | 37,534 | 27,423–27,425 |
| 4 | 0 | 0 | 0 | 1.55–1.61 |
| 5 | 3 | 0 | 0 | 1.57–1.62 |
| 6 | 0 | `0xff` | 37,602 | 27,427–27,434 |

With Offset2 zero, neither half hit a limit. Left means went from
144/188 to 188/144 counts and right means from 108/189 to 189/108
when TOP_CFG1 changed. Restoring the original offset brought back the
oscillation near 1.73 kHz. These results isolate the active transport
setting. They do not identify the mechanism generating that frequency.

**Relative polarity and scaling.** Repeated the [same four quiet
tones](#feedback-polarity-and-scaling-on-vicfg1219) once per TOP_CFG1
setting with Offset2 zero. Each row gives low/high peak counts from a
500 ms Hann window and low minus high phase. Impedance uses the factory
scale ratio times low/high amplitude with TOP_CFG1 set to 3.

| Drive | TOP 0 counts | Phase | TOP 3 counts | Phase | Inferred Ω | Model Ω | Model phase |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Left 800 Hz | 89.32 / 117.31 | +11.01° | 117.33 / 89.40 | −11.01° | 7.88 | 8.24 | −15.98° |
| Left 1,200 Hz | 123.17 / 149.51 | +3.45° | 149.52 / 123.10 | −3.47° | 7.29 | 7.70 | −5.83° |
| Right 800 Hz | 86.44 / 116.93 | +10.53° | 116.81 / 86.39 | −10.59° | 8.77 | 8.52 | −12.07° |
| Right 1,200 Hz | 120.07 / 148.98 | +3.08° | 148.95 / 120.02 | −3.07° | 8.05 | 8.11 | −4.01° |

The first plane tracked left and the second right. The undriven
plane measured at most 0.20 count at each tone. After exchanging
halves the amplitudes agreed within 0.13 count and phase within
0.07°. The two 250 ms halves of each driven window agreed within
0.12° at the displayed precision. No sample in the 41 complete periods
reached either limit.

The data support **current then voltage at TOP 0** and **voltage then
current at TOP 3**, low half first. The latter matches the traced DSP
input convention. Leave the DSP pair order unchanged for that setting.
The inferred magnitudes differ from the factory model by −5.33% to
+2.93% and phase by less than 5°. Reversing the assignment predicts
4.57–5.22 Ω, below both factory coil resistances. Inverting one sign
would shift phase by 180°. A common gain error or simultaneous inversion
would cancel in the ratio. Absolute scale and terminal polarity still
need an independent electrical reference. The left 1,200 Hz estimate
is slightly below nominal coil resistance. These are small-signal checks
at two frequencies, unsuitable for setting protection thresholds.

All eight captures restored the five temporary mixer controls and
returned SoundWire to runtime suspend. Both switches ended off, the
complete mixer checksum matched, the four PCMs were closed and kernel
taint was zero. No microphones, calibration or protection loop ran.
The [stale feedback problem](#dsp-behavior-when-speaker-feedback-stops)
remains open.

#### Calibration setup and feedback monitoring

**December 19, offline only.** Compared the Windows driver, the
tablet's ADSP image and the proposed Linux v6 series. The Windows
driver reads the numbered registry keys in ascending order. At RVAs
`0x87760–0x877ec` it uses an eight-byte stride and writes T0 four
bytes after R0. On the successful path it copies the array to the
packet at byte 20 and submits `0x080011f5` before `0x080011f4` for
tag `0x0401000b`. This establishes the order of the records in the
packet. The registry indices have no independent physical side labels.

In the PZ13 firmware, the VI setter dispatches these IDs to
`0xb03eb204` and `0xb03eaffc` respectively. Settings can be queued
until the input format is known. When the format handler calls
`0xb03ec97c`, the cached mode is considered first, then the cached
calibration. Each present record must match the speaker count. A
missing calibration pointer skips its update. The library expects
at least 12 + 4 × N bytes for the mode and 4 + 8 × N for calibration.
For two speakers both minimums are 20 bytes. Both host implementations
reserve 24 payload bytes after a 16-byte parameter header. The library
copies the two eight-byte calibration entries without transport padding.
The order of host submissions alone cannot establish a fault or prove
that the DSP is using the calibration.

**Private stereo candidate.** Built a separate review patch against
the proposed v6 `audioreach.c` and `q6apm.c` after patch 20. Verified
the input Git blob IDs, application and reversal. No change to the
public kernel series or tablet. Compiled the candidate's calibration,
event and VI packet functions on the Mac with Apple Clang 21,
`-O2 -Wall -Werror`, AddressSanitizer and UndefinedBehaviorSanitizer.
The harness substituted host memory, temperature and command responses.
It checked the following cases.

| Input or transition | Result |
| --- | --- |
| Empty cache, missing speaker, reversed or extra channel, wrong sample format | Rejected before runtime VI packet allocation. |
| Two valid pairs | Matched expected stereo mode, mapping 1–4 and calibration packet fields. The private Windows snapshot retained both Q24/Q6 pairs and zero reserved fields. |
| Missing thermal zone, read failure on either side or temperature outside the input range | No usable pair entered the cache. A successful 0 °C reading remained valid. |
| Partial event, inconsistent lengths or extra declared speaker | No partial calibration accepted. Low feedback left the run pending. Timeout failed it. |
| Recalibration, shutdown or speaker map replacement | Old pairs cleared. A late response after a map change could no longer populate the cache. A control write during an armed run returned busy. |
| Command allocation or send failure, cache invalidated during either submission | Setup returned an error. A successful send alone no longer logs that protection is active. |

These are deterministic host tests with locking stubbed. They cover
the VI setup functions only. They do not exercise kernel scheduling,
the physical temperature sensor, the playback graph or rollback of a
command already delivered to the DSP. A cached amplifier temperature
may itself be stale. No calibration was sent to hardware.

#### Checking both temperature readings before calibration

**December 20, offline.** The WSA884x driver can measure temperature
only while its power amplifier is off. With the proposed v6 thermal
callback, a nonzero cached value can still reach the calibration code
while the amplifier is on. The original reader also ignores individual
register errors and checks the computed temperature. In a simulated
read, losing the low byte changed 25 °C to 22 °C. Both passed that
range check. A duplicate thermal zone could also fill both slots.

The [private follow-up](build-validation.md#temperature-errors-and-speaker-pairing)
reads two distinct zones before arming automatic calibration, while the
codec can still take new readings. It requires every register operation
to succeed and keeps the pair with that run until both the resistance
event and the feedback checks pass. An expired run, a map change or
shutdown discards the pair. Equal temperatures from distinct zones are
valid. Ordinary hardware monitoring can still read the cached value.

The test uses a 2.88 s deadline derived from the bench reader schedule.
This gives no bound on voice coil heating. The actual power sequence,
sensor accuracy, bus freshness and physical order remain unverified.
Even when software rejects a result, a failed register restore could
leave hardware in a different state. Keep automatic calibration disabled.

#### Matching the two amplifier temperature readings

**December 20, offline.** The proposed v6 machine driver looks for
codec interfaces named `VI` in link order. The PZ13 kernel has one
`SPKR` interface per WSA884x and no such `VI` interface. The compiled
device tree connects two amplifiers, the SoundWire controller and the
WSA macro to playback backend 105.

| Slot | Codec prefix | SoundWire ID on link 0 | Playback port | Feedback port |
| --- | --- | ---: | ---: | ---: |
| 0 | SpkrLeft | 0 | 1 | 10 |
| 1 | SpkrRight | 1 | 4 | 11 |

The private board adapter checks these fields and requires both chips
on the same bus. It binds the codec components without reading sensors
at card startup. A mismatch clears the map and any prior calibration
while allowing the card to finish initialization. Link exit drops both
references before component removal. No new mixer or thermal interface
was registered on the tablet.

The first reader could combine temperatures from opposite sides of
a reset. Both codecs could report ready again by the end of the
second read. The revision counts detach and amplifier power-up events
on each codec and discards both temperatures if either counter changes
during sampling. The [host tests](build-validation.md#arm64-speaker-driver-and-temperature-pairing)
exercise software notifications. They cannot detect an unreported
reset, a stale bus reply or a plausible but inaccurate sensor.

The table describes Linux routing. It cannot assign the two saved
Windows resistance values to the physical speakers. The hardware
sequence, including restoration after a failed sensor access, still
needs independent verification. Keep calibration disabled and retain
the existing amplifier limits.

#### Restoring the amplifier after a temperature read

**December 20, offline.** Reading the initial temperature changes two
controls on each WSA884x. In the private driver replay a lost write
could leave the ADC control at `0x02` or the amplifier bypass at
`0xe7`. The cache showed the expected `0x03` and `0x00` in both
cases. An explicit write error discarded the temperature but still
allowed the codec to unmute. A silently dropped write could also
leave a usable temperature.

The revised reader requires an idle amplifier, compares the cached
controls with live reads, then checks the temporary settings. It
reads the sensor and trim bytes twice. A single missing low byte
had turned a simulated 25 °C into a plausible 22 °C. The reader
writes each original control twice and checks both again at the end.
An error on the first restore discards the sample even if the second
works. An uncertain final state blocks further reads and unmute on
that codec until reprobe. Mute remains available.

The [fault tests](build-validation.md#amplifier-temperature-restore-tests)
found a remaining failure. If both bypass clears disappear and three
reads return false zeros, software accepts the sample with bypass
still set. This was a simulated fault. Repeating a read on the same
bus cannot independently establish the amplifier state. The guard
also cannot silence a running amplifier over a failed bus. Keep
automatic calibration disabled pending an independent way to verify
the hardware state.

#### Preserving the initial temperature in the DSP message

**December 20, offline.** The Windows query also changes amplifier
controls. For the [selector 5 path](#active-soundwire-and-dsp-conversion-on-vi1219)
the codec driver stores `0x40000005` at RVA `0x56060`. The temperature
query checks that value at RVAs `0x26d40–0x26d60`. The matching branch
issues eight writes, including setting and later clearing the global
amplifier enable at `0x3430` under the Linux WSA884x register map.
The separate sequence using `0x3416` belongs to selector 4. Neither
path provides a passive temperature query. These are static calls
in the local Windows binary. Actual bus activity remains unknown.

The private Linux reader had converted to whole degrees before
scaling to the DSP's 1/64 °C units. With synthetic trim codes 320
and 800, sensor codes 421 and 427 became 23 and 25 °C. The Windows
conversion gives 23.65625 and 25.65625 °C. The revised reader keeps
the fraction through the paired callback, calibration cache and
`0x080011f5` message. The hardware monitor still reports whole
degrees in millidegree units. No Windows register sequence was ported.

For new calibration samples the prototype rejects trim bytes outside
the [Android driver's expected ranges](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L1638-L1652).
That driver logs a warning. Treating the warning as a failure is a
test policy. The PZ13's actual trim values remain unverified.
The [conversion tests](build-validation.md#initial-temperature-precision)
establish message precision only. They provide no independent measure
of coil temperature or proof that the amplifier returned to idle.

#### Calibration failures during speaker setup

**December 20, private host replay.** Testing the temperature reader
in isolation missed a failure earlier in the speaker setup sequence.
In the graph 105 replay, a new calibration request left the old pair
of resistance and temperature records available until the feedback
module ran. When the first format command failed, that module never
ran. After the request timed out, the next normal setup sent both old
records. In another run a temperature error arrived after three format
submissions and three module enable calls. Closing a second handle
with no calibration token could also cancel the first handle's run.

The [revised experiment](build-validation.md#speaker-setup-and-calibration-ownership)
discards the previous result when accepting a request. It checks the
stereo profile and both temperature readings before the module loop.
Only one setup can consume a request. Closing a handle can cancel
only its own attempt. The normal path requires both records from the
same successful monitored run. Restoring numbers through the mixer
cannot supply that evidence. The test still accepts identical
temperatures from distinct sensors.

**Reopening after a failed close.** The LPASS playback caller closes
its handle on a format or prepare failure. A second handle can keep the
underlying graph alive. On final release the earlier code discarded
the DSP close result and released the graph ID even after a timeout.
The private revision reserves the protected speaker graph for one
handle and blocks reopening it on the same AudioReach instance after an
unconfirmed open or close. It also requires a valid configuration at
Prepare and checks the result again before and after Start. A failed
Stop prevents the next setup on that handle, including when the caller
ignores the Stop error.

This limits what the host can try next. A failed command can still
leave the DSP or an amplifier running. Verify teardown, physical mute
and recovery after a DSP restart before relying on it. Neither this
graph nor automatic calibration is deployed.

#### Monitoring during playback

**Live monitoring limit.** The [public excursion statistics record](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L1134-L1168)
includes a frame number. Checked the installed VI getter's jump tables
at `0xb0648d64` and `0xb0648d7c`. Both the statistics query
(`0x080011fe`) and calibration readback (`0x080011f5`) go to the
unsupported handler at `0xb03ebf74`. The [calibration result](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/sp_vi.h#L536-L575)
query (`0x080011f8`) requires an active library in mode 1. Normal
playback uses mode 0. These paths cannot establish feedback freshness
during playback. Even a moving shared frame number would not show
that both current and voltage are live on each side. Check each path
independently and measure the playback response on a dummy load before
relying on the protection loop.

#### Four-channel feedback check on vitop1219

**December 19, ninth capture on the same diagnostic boot.** With
[Offset2 zero and TOP_CFG1 set to 3](#feedback-transport-on-vitop1219),
played different pitches on the two speakers simultaneously. Over four
seconds the left channel selected 800 or 1,200 Hz according to
`01101001011001010011` and the right used the other pitch. Each 200 ms
slot had 20 ms ramps and a peak of 320 signed 16-bit counts per side.
Aligned all four signals together at 500 ms into the recording. Scored
the central 120 ms of each slot in 10 ms windows. A pass required the
expected tone to reach 10 counts and at least five times the other tone.

| Reading | Passed windows | Minimum expected peak, counts | Maximum other peak, counts | Worst separation |
| --- | ---: | ---: | ---: | ---: |
| Left voltage | 240/240 | 58.09 | 0.65 | 39.50 dB |
| Left current | 240/240 | 44.03 | 0.69 | 36.17 dB |
| Right voltage | 240/240 | 57.98 | 0.74 | 38.44 dB |
| Right current | 240/240 | 42.69 | 0.75 | 36.30 dB |

All five temporary mixer controls, both switches and the two port
banks were restored. The complete mixer checksum matched, all four
PCMs closed, SoundWire suspended and kernel taint stayed zero.
The converter bypass had no speaker protection processor in the path.

**Delivery timing.** At 8 kHz and eight bytes per frame, the 6,144-byte
capture minimum and 480-frame step in `q6apm-dai.c` make 960 frames
the smallest period. With four periods buffered, 40 intervals between
successive 7,680-byte reads from the capture process ranged from
119.63 to 120.38 ms with median 120.005 ms. This measures delivery
cadence. Sample age, end-to-end delay and DSP reaction time remain
unknown. A reader checking 10 ms windows still receives them in batches.

**Simulated faults.** After restoration, replaced the tail of one
reading at a time in memory, starting 1.06 seconds into the pattern.
Zero, a held sample, repeated playback of the preceding 960 samples
and substitution from the opposite side all failed the first affected
window on all four readings. This result depends on the selected
pitch transition. A repeated tone at the expected frequency can pass.
No feedback was interrupted on the device.

**Host callback test.** Compiled the diagnostic source's capture
branches of `graph_callback` and `event_handler` with stubbed ALSA and
DSP calls. A matching address triggered a period notification and a
new read even with a DSP error, a size of 0, 3,840 or 7,696 bytes,
a different mapping handle or the next slot arriving out of order.
An address mismatch advanced the pointer without notifying ALSA.
A failed requeue left the simulated stream marked running. These
were synthetic inputs. No such error was observed in the tone data.

A host-only check before pointer advancement required a successful
completion with the expected ring slot, mapping, address and full
7,680 bytes. It accepted 42 consecutive completions across ring wraps,
rejected the cases above, truncated payloads and duplicate slots, and
kept the failure latched. Use only the common first five fields for
this comparison. The [AudioReach V2 response](https://github.com/AudioReach/audioreach-graphservices/blob/76d04ffb30caa1fe609b94f9f6081210cb962fc1/spf/api/modules/rd_sh_mem_ep_api.h#L353-L435)
has 14 words and puts the timestamp immediately after the byte count.
The pinned Linux declaration inserts an offset and has 15 words.
The [firmware replay](#which-sample-the-dsp-reports) subsequently
confirmed the 14-word layout for the tested response path. A
completion check alone misses absent callbacks and old samples in a
valid buffer. It also cannot establish how the factory DSP path
reacts to a lost input.

#### Quiet feedback and stale samples on vitop1219

**December 19, tenth capture on the existing diagnostic boot.** The
tablet played seven seconds of digital silence. The converter bypass
returned five seconds of 8 kHz feedback with Offset2 zero and TOP_CFG1
set to 3. Split each of 41 complete periods into two 960-word planes
and checked each half-word separately. Omitted the final partial period.
Intervals between reads ranged from 119.51 to 120.49 ms, median 120 ms.

| Reading | Range in counts | Changes between adjacent samples per period, out of 959 | Fewest differences from any of the previous four periods, out of 960 |
| --- | ---: | ---: | ---: |
| Left voltage | 182–194 | 777–838 | 733 |
| Left current | 136–149 | 775–821 | 751 |
| Right voltage | 183–195 | 801–844 | 736 |
| Right current | 101–114 | 753–821 | 749 |

No reading was constant or repeated a previous period exactly in
these 164 observations. After restoring the five routes, the two
parameters and the mixer, a RAM-only check substituted zero, a held
value or one of the four preceding periods for a single reading. All
888 substitutions were detected (37 periods × 4 readings × 6 cases).
The test retained only measurements. Both port banks reverted, all
PCMs closed, SoundWire suspended and kernel taint stayed zero.

**[Offline diagnostic driver candidate](build-validation.md#december-19-2026-feedback-completion-checks).**
The PZ13 graph 2 capture uses 7,680-byte reads with a new nonzero
request token for each submission. The candidate checks the expected
slot, token, source endpoint, mapping, address, payload length, status
and byte count before advancing the pointer. It checks both halves on
both amps for constant values and exact repeats against four prior
periods. Detection latches a capture error until close. The ring
contains only feedback samples and the history is cleared on release.

The candidate requests a 360 ms ALSA blocking read timeout and rejects
a completion after a gap of at least three periods. This diagnostic
choice allows scheduling variation. ALSA's blocking wait can restart
after a wakeup. With no new callback and no blocking reader, there is
no independent timer. No part of this check attenuates the speakers.

Host tests exercised the changed read, completion, notification and
queueing code with synthetic inputs. They covered 42 valid returns,
ring and token wrap, 17 invalid replies, a delayed reply after slot
reuse, initial submission and requeue failures, a short DMA area, and
24 single-channel freezes and repeats. An ordinary capture kept its
original token sequence. Locks, ALSA and the DSP transport were stubbed.
The installed firmware's token echo and actual completion layout still
need validation. This detector can miss partial freezes, changing
noise on old data, longer repeats and stale estimates within the DSP.
A legitimate constant signal could also stop the diagnostic. The
single silence run cannot establish a general false-positive rate.

#### Feedback driver on vicheck1219

**December 19, one [diagnostic boot](build-validation.md#december-19-2026-vicheck1219-diagnostic-boot).**
The updated driver ignores replies after capture stops. On the tablet
it accepted 43 periods on each of two separate opens with no latched
error. The first response on both opens had a **56-byte V2 payload**
describing 7,680 bytes of data. This matches the length of the 14-word
AudioReach declaration. The endpoint, per-request token, mapping,
buffer address, status and length checks passed through repeated
four-slot ring wraps. The length alone cannot establish the meaning
of every field after the first five words. No timestamp was decoded.

Both checks used the converter bypass, active Offset2 zero on master
ports 10 and 11 and TOP_CFG1 set to 3. The DSP delivered 43 complete
periods to the kernel per open. Each five-second userspace capture
contained 41 complete periods and a partial tail. Only the complete
periods were scored.

| Check | Read intervals, ms | Median, ms | Result |
| --- | ---: | ---: | --- |
| Digital silence | 119.60–120.53 | 120.00 | All 164 single-channel periods varied and none repeated a prior period within the last four. |
| Four seconds of stereo tones | 119.42–120.56 | 120.01 | All 960 scored 10 ms windows followed the expected pitch. |

The [stereo pattern](#four-channel-feedback-check-on-vitop1219)
aligned at 490 ms. Worst separation was 36.64 dB for left voltage,
36.08 dB for left current, 41.11 dB for right voltage and 32.58 dB
for right current. The silence and tone analyses detected 888 and
16 substitutions respectively on copies in memory after restoration.
No live feedback input was disrupted.

Both switches, the five routes, both port banks and the complete mixer
checksum returned to baseline. All four PCMs closed and SoundWire
suspended. Kernel taint and the root filesystem error count were zero.
Early boot logged ramoops header errors. There was no pstore record
afterward. No amplifier fault was observed during capture.

**Startup order.** Both successful runs had playback running before
feedback capture. On the same boot a third check opened feedback alone.
The driver rejected its first completion after 124 ms and accepted zero
periods. Both SoundWire ports opened with Offset2 zero. The endpoint,
56-byte payload, token, returned mapping, address, 7,680-byte size and
zero status looked correct. No earlier period existed to repeat. A
constant lane could explain the rejection, but the log did not identify
the failing predicate or establish the contents of any lane. The test
ended before active TOP_CFG1 readback. The five routes, two switches
and mixer checksum returned to baseline. All four PCMs closed, SoundWire
suspended and kernel taint was zero. There was no playback or microphone
capture in this check.

The first two runs establish valid per-speaker data transport on this build.
An error stops diagnostic capture only. The Windows protection graph
was absent, so the run supplies no evidence of output attenuation,
temperature accuracy or fault recovery under load.

#### Playback watchdog with simulated feedback loss

**December 19, private driver experiment, [ARM64 VM only](build-validation.md#december-19-2026-playback-watchdog).**
The PCM driver's ordinary STOP trigger resets stream bookkeeping.
The front end normally asks the DSP to stop during close or another
prepare. A capture error or an ALSA playback underrun alone therefore
does not guarantee an immediate DSP stop request.

The experiment adds a default-off option to the diagnostic driver.
It restricts playback on the PZ13 to a privileged MultiMedia2 PCM
open. The first version required a validated MultiMedia3 feedback
block before playback preparation. The feedback-only check above
showed why that order is unreliable. The topology copy matched the hash used for
the diagnostic. Playback uses the shared-memory write endpoint
`0x6010` in subgraph `0x4002`. Feedback uses read endpoint `0x6024`
in `0x4003`. The experiment rejects unexpected graph, subgraph or
endpoint IDs, multiple subgraphs and push/pull mode. It assumes the
diagnostic routing and separate checks of the SoundWire settings.

The driver checks the last accepted block before each new playback
period. A separate delayed work item checks the deadline even if no
more callbacks arrive. It latches a fault, requests an ALSA XRUN,
then calls the graph stop function outside the spinlock. Ordinary
recovery requires closing both streams. An unsuccessful command or
a shared graph that remains started blocks new supervised opens for
the lifetime of the component.

| VM stimulus | Result |
| --- | --- |
| Feedback already open without a valid block | Playback preparation refused entry. |
| Six more good blocks at nominal 120 ms intervals, followed by no callbacks | ALSA stopped playback and the mock transport received one stop for `0x4002`. The three revised runs each reported 368 ms from the last accepted block through work completion. |
| Repeat only left voltage, left current, right voltage or right current | Each repeat passed the packet identity checks and triggered an XRUN and one playback stop request. |
| Error reply, capture close, suspend or valid data just after a fault | Playback stopped. A late good block could not clear the fault. |
| Fault after preparation but before START | The graph stop was requested even though ALSA had no running stream to interrupt. START was refused. |
| Fault during a batch of submissions | The write already in progress completed. The next period was rejected. |
| Normal close or close racing pending stop work | One stop request per open. No work remained pending after teardown. |
| Simulated timeout or second graph user | Reopening stayed blocked, including when the shared reference count prevented a stop command. |

**Starting with silence.** The revised experiment allows playback
to start first. It splits the fixed DMA allocation into separate ALSA
and DSP rings and requires interleaved writes with memory mapping
disabled. Until all four feedback lanes pass validation it consumes
the application's samples and submits zeros. It discards that audio.
The first valid block shortens the deadline from two seconds after
graph startup to 360 ms after that block. A fault requires closing
both streams and cannot return playback to the startup phase.

In three ARM64 VM runs, four nonzero input periods produced four
all-zero DSP submissions. After a valid block, the next four periods
matched the input byte for byte across ring reuse. Subsequent loss of
callbacks produced a stop in 388, 376 and 392 ms. With no feedback
open, the stop took 2,008, 2,012 and 2,012 ms. A constant first lane,
a valid reply at the expired deadline, a fragment pointing into the
application ring and a backward write pointer each stopped the test
without submitting application audio.

Both deadlines are diagnostic settings. Workqueue
scheduling adds delay. The AudioReach synchronous command can itself
wait five seconds for a response after submission. This experiment
cannot recall queued samples, establish a safe exposure time, detect
every stale estimate inside the DSP or interrupt an unresponsive
amplifier independently. The VM substituted the transport and speaker
hardware. The following hardware test covered a controlled close
and an absent stream at startup. Physical attenuation under fault
still requires independent measurement on a suitable load.

#### Silent playback watchdog on viwatch1219

**December 19, one [diagnostic boot](build-validation.md#december-19-2026-viwatch1219-diagnostic).**
This revision allows the root-only watchdog switch to change only
while the component has no open streams. The switch defaults to off.
With supervision on, the driver replaces input with zeros during
startup. After receiving valid feedback it checks each copied period
for nonzero samples and refuses to submit any such period. Both
hardware checks supplied only zeros through the four-channel 48 kHz
S16_LE MultiMedia2 PCM. Each playback period was 960 frames (20 ms).
The client kept the playback handle open through the stop so normal
playback close could not account for the result.

| Test | Observations |
| --- | --- |
| Start playback, open feedback, then deliberately close feedback | Both SoundWire ports had Offset2 zero and TOP_CFG1 read 3. The driver accepted 17 feedback periods. Userspace checked 16 complete periods on all four lanes for variation and repeats. Playback recorded 50 muted periods followed by 96 checked zero periods. ALSA entered XRUN and the graph 1 stop returned zero. |
| Start playback and never open feedback | Only the watchdog switch changed. Both sensing settings remained off. All 106 submitted periods were muted. ALSA entered XRUN 2,003.18 ms after preparation returned. The graph 1 stop returned zero. |

The kernel logged 3.316 ms and 2.918 ms respectively between the
worker's fault message and the successful stop return. Those intervals
exclude detection delay and workqueue scheduling. In the first run
the client observed XRUN 15.59 ms after beginning feedback teardown.
The second run includes queued periods, so multiplying 106 by 20 ms
would overestimate elapsed time. The synchronous command path checks
the DSP reply opcode and status. Neither the reply nor the PCM state
measures voltage at the speaker terminals.

Afterward all five routes and three switches were back at baseline,
the complete mixer checksum matched, all four PCMs were closed and
SoundWire suspended. Kernel taint and root filesystem error count were
zero. Boot still logged the earlier APM readiness timeout, MultiMedia1
routing warning and ramoops header errors. No stop timeout occurred.

#### Silent tests with both streams open

**December 19, one [viwatch1219-stall boot](build-validation.md#december-19-2026-viwatch1219-stall-tests).**
The client held both PCM handles open and submitted only zeros. Each
trial began with 12 accepted feedback blocks. The two faults were
injected in software. The amplifier return path stayed intact.

| Trial | Evidence at the stop | Injection to watchdog trip | Trip to DSP stop reply |
| --- | --- | ---: | ---: |
| Withhold successful watchdog updates after block 12 | The driver accepted 15 blocks. Feedback was still running when playback entered XRUN. | 363.337 ms from the last update | 2.928 ms |
| Substitute the previous right-current lane in the validator only | The next block arrived 120 ms later with valid endpoint, token, mapping, address, size and status. The validator rejected it and both PCMs entered XRUN. | 0.584 ms from substitution | 2.877 ms |

Each trial produced one graph 1 stop with a zero return code before
either handle closed. The driver muted 50 startup periods in each run
and checked another 84 and 72 zero periods respectively. The boot-time
APM timeout preceded both trials. Neither stop timed out.

The timestamps measure kernel events. The repeat interval excludes
time waiting for the block. Neither interval measures how long the
speaker terminals remain driven. Actual loss of callbacks was tested
only in the VM. A hung DSP, physical attenuation under load, thermal
limits and excursion protection remain unverified.

After each check the five routes, mixer checksum and all diagnostic
switches returned to baseline. SoundWire suspended. All four PCMs
closed, kernel taint and the root filesystem error count were zero,
and the watchdog was off. Amplifier settings and EQ were unchanged.

#### When a single feedback input falls to noise

The [firmware experiment](#from-voltage-and-current-faults-to-playback)
showed that fresh, varying samples can hide a missing input. A private
Linux diagnostic now compares voltage and current **within each speaker**
after the constant and replay checks. Each comparison removes the mean
of each signed half-word stream. It flags a pair when one AC RMS is at
most 8 counts and the other is at least 24 counts. The implementation
compares `n × sum(x²) − sum(x)²` with squared thresholds times `n²`.

These are trial thresholds. The [silent run](#quiet-feedback-and-stale-samples-on-vitop1219)
spanned at most 13 counts per input, bounding its standard deviation
at 6.5 counts. The weakest measured 800 or 1,200 Hz component in a
scored 10 ms window had 42.69 counts peak, about 30 counts RMS.
No raw tablet recording was retained for replay.

The [offline tests](build-validation.md#december-19-2026-feedback-pair-check)
covered all 960 possible loss positions for each of the four inputs
using synthetic steady tones, DC offsets and independent noise. With
only a 120 ms block check, prior activity could mask the loss for
235.875 ms. Also checking the final 40 ms of the same block cut the
longest simulated delay to 158.625 ms. This counts samples until the
first rejected block. Scheduling, DSP stop and physical output decay
add unknown time.

Both inputs falling to varying noise together still look like silence.
A weak remaining input can miss the activity threshold, and a healthy
reactive load could produce unequal levels. Before using the rule for
playback, compare against an independently timed per-speaker drive
reference and measure false trips over frequency, level and transients.
No change to the tablet or public kernel.

#### Checking for loss of both readings on a driven speaker

**December 19, private [ARM64 VM and host tests](build-validation.md#december-19-2026-playback-reference).**
The earlier VM used two playback slots and 10 ms periods. The new VM
uses the [tablet's silent-test layout](#silent-playback-watchdog-on-viwatch1219)
with eight 20 ms periods, four interleaved S16_LE slots at 48 kHz,
and separate application and DSP buffers. The diagnostic looks for
800 or 1,200 Hz in slots 0 and 2 using a fixed-point Goertzel filter.
The trial threshold is 192 peak counts in the private PCM ring. The
earlier 320-count test tone was measured at the client, upstream of
mixing and volume. Its PCM ring level is unknown.

Each write gets a fresh token and two activity bits. Only the next
expected slot's matching reply can advance playback. Checks cover
payload size, endpoint, token, status, metadata status, memory map
and DMA address. Active replies spaced 10–30 ms apart must span
100 ms and the most recent must be at most 30 ms old. If both readings
on that side are at or below 8 counts AC RMS in the final 40 ms of a
feedback block, the watchdog requests a stop. It ignores a quiet
opposite speaker. A gap, burst or stale reply breaks the timing
assumption. The test cannot detect all failures during these intervals.

All five synthetic loss cases tripped once per boot. These covered
either speaker driven alone, either pair dropping out under stereo
drive and all four readings falling to noise together. The normal
PCM submission gate still accepts only silence under supervision.
The VM supplied its active fixtures directly to the write function
with a simulated transport. No tablet audio was submitted.

**Timing sensitivity.** With a steady synthetic tone, exact 20 ms
replies and both readings already at noise, the latest flag was
219 ms after the first active reply over 120 one-millisecond alignments
of the 120 ms feedback clock. This excludes DSP stop and physical decay.
For a healthy 800 Hz response delayed relative to the first active
reply, the earliest false stop was at 99 ms lag (1/120 alignments).
At 120 ms lag, 22/120 alignments gave false stops. These are constructed
cases, not measured error rates.

Before considering this for hardware, verify the firmware's write
reply format, token echo and cadence in silence. Separately measure
the timing and amplitude of acknowledged PCM against the actual
feedback on each side. The previous user-space playback alignment
does not give that delay. A write reply cannot establish terminal
voltage. The two test frequencies do not cover arbitrary audio.

#### Silent PCM timing on viwatch1219-stall

**December 19, same tablet boot, original diagnostic driver.** No
playback-reference code ran on the tablet. The original playback
pointer returns the last frame of a completed period. An initial
assertion expecting whole periods stopped after eight muted writes,
before capture opened. The five temporary routes and switches were
restored and checked. For 960-frame writes the corrected observer
computed completed periods as writes plus `floor((available + 1) / 960)`
minus eight. It still wrote only when at least 960 frames were free.
The two starts together queued 335 zero periods (6.70 seconds).

| Observation during the completed check | Result |
| --- | --- |
| Playback writes | 327 periods, 50 muted and 277 checked by the driver |
| Playback progress | 320 periods in 314 observed advances. Six periods shared polling intervals with other completions. |
| Interior playback intervals after dropping 16 initial and four final advances | 293 intervals, median 19.784 ms, range 12.443–84.236 ms. Two exceeded 30 ms. |
| Feedback delivery | 46 blocks read, 45 intervals, median 119.959 ms, range 118.668–121.308 ms |
| Feedback read relative to most recent observed playback advance | Median 8.216 ms, range 7.652–9.420 ms |

The longest polling gap was 76.167 ms. The observer also inspected
registers during the run. A long polling interval cannot establish a
late DSP reply. The 8.216 ms figure is the relative timing of two
user-space observations during silence. It cannot determine which
playback period produced a given feedback sample or rule out the
99 ms false-stop case above. Timestamp both completions in the driver
and match a known waveform before relying on timing for a stop.

Closing feedback caused playback XRUN and one successful graph stop.
The kernel counted 47 accepted feedback periods with no validation
failure. Both active feedback offsets were zero and TOP_CFG1 was 3.
After cleanup all four PCMs were closed, the full mixer checksum
matched, the trial and three switches were off, SoundWire suspended
and kernel taint was zero. The test used no microphones or audible
stimulus. Amplifier gain, calibration and EQ were unchanged.

#### Matching quiet pulses to feedback on viwatch1219-stall

**December 19, same diagnostic boot.** With the experimental watchdog
off, the tablet sent eight isolated pulses directly to MultiMedia2 at
48 kHz, S16_LE, in slots 0 and 2. Each speaker received two pulses
at each of 800 and 1,200 Hz. Each pulse lasted 240 ms with 10 ms ramps
and a peak of 96 counts. The other three slots carried zeros. This
test skipped the desktop EQ. It did not change its configuration.

The observer timestamped each PCM pointer advance separately from the
read. For 960-frame reads, the number of completed capture periods was
the number already read plus `floor((available + 1) / 960)`. The first
advance made 959 frames available. Waiting for a full read added one
period. The 45 reads followed their own pointer advances by
119.733–121.151 ms, median 120.417 ms. Counting read time as signal
time would have exceeded the [simulated false-stop threshold](#checking-for-loss-of-both-readings-on-a-driven-speaker).

For each reading, project 20 samples (2.5 ms) onto the two test
frequencies. Interpolate the rising and falling half-height crossings.
Treat each pointer advance as the end of its period and count back to
the crossing using that stream's sample rate. Compare to the ramp
midpoints at 5 and 235 ms in the playback pulse. The playback and
feedback polls bracketing these edges were at most 0.727 ms apart
within each stream. Polling elsewhere took up to 78.2 ms.

| Reading | Median tone peaks by pulse, range in counts | Largest opposite speaker median at that pitch | Delay range over eight edges |
| --- | ---: | ---: | ---: |
| Left voltage | 59.58–59.71 | 0.57 | 5.695–6.655 ms |
| Left current | 45.28–49.24 | 0.62 | 5.750–6.791 ms |
| Right voltage | 59.43–59.60 | 0.52 | 5.766–6.852 ms |
| Right current | 43.98–47.86 | 0.59 | 5.823–6.698 ms |

The median estimated delay was **6.465 ms** across 32 edges. This
relates the playback and electrical feedback streams on this boot.
Block delivery still takes up to a period in the nominal case. These
numbers do not measure acoustic latency, a DSP stop or physical mute.
All nine feedback blocks selected by known pulse timing after 100 ms
had at least one reading above 36 counts AC RMS in the last 40 ms.
The prior 192-count detector would never have armed at this level.

The [revised VM check](build-validation.md#december-19-2026-quiet-pulse-reference)
uses 64 peak counts for these diagnostic tones only. The initial
and final ramp periods each average about 72 counts of tone amplitude.
The lower threshold lets both count toward sustained drive without
raising playback level. Recheck against other frequencies, transients
and real completion timestamps before extending this to ordinary audio.

The kernel accepted 46 feedback blocks without validation errors.
Both active offsets read zero and TOP_CFG1 read 3. Afterward all five
routes and both switches were restored, the full mixer checksum matched,
all four PCMs closed, SoundWire suspended and kernel taint was zero.
No microphone opened. Only measurements were retained. Gain,
calibration and the protection settings stayed unchanged.

#### Queued audio after an ordinary playback stop

**December 19, viwatch1219-stall, watchdog off.** Could a queued tone
still be heard if the application stopped playback but kept the handle
open? Two direct ALSA trials used the same signal on both speakers at
96 counts peak, 48 kHz, signed 16-bit, slots 0 and 2. The desktop EQ
was outside this path. Both trials submitted 148 periods of 20 ms.
At the 141st observed playback advance the player called
`snd_pcm_drop()` and made no more writes. That left 140 ms outstanding
by the ALSA pointer. The DSP's actual queue depth was unknown.

A 1,200 Hz reference ran from −560 to −480 ms relative to the intended
stop. An 800 Hz tone straddled it (−200 to +40 ms). The identical
1,200 Hz pulse was queued at +60 to +140 ms. A MacBook microphone
recorded in RAM at 44.1 kHz. Only measurements were kept. Aligned
using the two pre-stop sounds, the analysis compared median 1,200 Hz
amplitudes in the middle 50 ms of each pulse using 10 ms windows.

| Playback action | Drop duration | Reference above background | Queued window vs reference |
| --- | ---: | ---: | ---: |
| Drop, keep open until feedback error | 0.078 ms | 32.5 dB | −32.4 dB |
| Drop, close immediately | 0.087 ms | 37.3 dB | −40.5 dB |

Neither queued pulse was detected. Both windows were near background.
The difference between rows does not establish that closing helps.
The Mac and tablet had independent clocks. These times measure syscall
duration, not acoustic cutoff. The first handle closed on error, so
its open time through the entire marker window is unconfirmed.

In both trials the feedback driver accepted 18 blocks, userspace read
17 and the next completion was rejected after playback stopped. Capture
entered XRUN. The 120 ms gap and logged reply fields looked normal.
The rejection log does not distinguish a constant input from a repeated
block or every other validation failure. The truncated electrical data
cannot establish silence or timing at the marker. After each trial all
five routes and both switches were restored, mixer checksums matched,
all PCMs closed, SoundWire suspended and kernel taint was zero.

The pinned kernel offers a plausible explanation for the acoustic result.
Both Drop and a running playback XRUN reach `snd_pcm_do_stop()`.
In `sound/soc/soc-pcm.c`, the last active playback client triggers
the shared backend stop. The speaker link includes both WSA884x codecs.
In `soc-dai.c` trigger-time mute calls `wsa884x_mute_stream()`, which
requests clearing CSR gain enable and global PA enable on each codec.
The LPASS trigger itself sends no graph stop on STOP. This distinction
matters for the [simulated front end](build-validation.md#december-19-2026-queued-stop-checks).

On a feedback fault the diagnostic watchdog requests a playback XRUN
and then separately requests a DSP graph stop. The codec ignores both
write results, the trigger ignores the mute result and ALSA completes
STOP unconditionally. A second active client can also keep the backend
running. Neither the ALSA state nor a DSP acknowledgment verifies
both physical outputs. The two trials tested
ordinary stops only. A feedback failure during driven playback,
per-side cutoff time and amplifier write failures remain unverified.

#### Where to check both amplifiers

**December 20, [host replay](build-validation.md#stereo-trigger-rollback-and-readback).**
The two codecs share one playback backend. Reporting an error
from the individual mute callback leaves the ASoC trigger result
unchanged. Reporting it at the end of Stop can restore the
backend's active reference and prevent the frontend from seeing
Stop. In the fixture a separate pair fault blocked restart while
both mute requests and frontend cleanup completed.

Check both sides after the DAI callbacks have run. A failed
Start needs the trigger marks so that rollback includes both
devices. A failed Stop needs evidence from each amplifier even
when the other has already failed. An LPASS graph that started
before the first amplifier check could remain marked started
after rollback. The graph still needs its own
[stop acknowledgment](#matching-the-dsp-reply-to-the-current-stop).

The additional status reads caught a false zero in one enable
bit when the state machine still showed playback. Consistent
old replies or a permanently lost disable remain unresolved.
Hold the device references through verification and prevent a
new stream racing those reads. The desktop fixture did not test
concurrent teardown, suspend or a live trigger deadline.

#### What the playback stop acknowledgment covers

**December 20, source review and [host replay](build-validation.md#stopping-both-playback-graphs).**
The PCM frontend starts its graph in prepare. The LPASS DAI
starts the output graph on the first start-like trigger. In
`q6apm-lpass-dais.c`, the trigger ignores Stop, suspend and
pause push. Shutdown stops the port if still marked started.
Consequently a successful watchdog stop on graph 1 says
nothing about a separate stop of the speaker backend. Both
amplifiers can mute while the backend remains started.

The test kept the normal restart behavior and requested both
graph stops after a fault with exclusive use. A healthy second
client sharing the backend complicates this approach. Waiting
for that client to stop leaves the path active. A real fault
policy must account for every active client.

The PCM core discards errors from both Stop and the later
`sync_stop` hook. The latter can join outstanding work before
prepare, but an idle open stream need not prepare again. Latch
the fault independently, check it on prepare and start, and
keep both device references until the stop work finishes.
The fixture did not test concurrent teardown or removal.

#### Amplifier status during silent watchdog stops

**December 19, viwatch1219-stall, same tablet boot.** The normal
SoundWire write path in `drivers/soundwire/qcom.c` checks FIFO space
and submits the command. For an individual slave it returns
`SDW_CMD_OK` without a device acknowledgment. Both enable fields in
`sound/soc/codecs/wsa884x.c` are cacheable. In an [ARM64 VM with a
simulated bus](build-validation.md#december-19-2026-amplifier-mute-readback),
silently discarding a successful-looking write left the cached bit
clear while the modeled device bit remained set. A repeated mute sent
no new write. An explicit bus error behaved differently. The cache
entry was dropped and a subsequent read saw the active bit, though the
codec still returned success. A bypassed read caught both faults but
could be fooled by a false zero from the bus.

On the tablet, sampled **volatile** state registers on each WSA884x
through bounded reads of the existing regmap debug interface. The
devices were runtime active and cache-only mode was off. No debug
command, cache change or register write was used for observation.
Checked both devices' chip and bus IDs on every sample. The cached
enable bits were recorded separately. The [Android fault handler](https://github.com/LineageOS/android_kernel_ayn_cq8725s-modules/blob/7983d7506cb7bd6f3e38d1e87eee9e37bf497c34/qcom/opensource/audio-kernel/asoc/codecs/wsa884x/wsa884x.c#L594-L625)
checks the low five bits of STA1 on a power-up error. That field alone
was zero even during successful playback here.

All four trials played digital silence. Each amplifier was sampled
twice while playing and again after Stop or playback XRUN, **before
closing the playback handle**. The first two trials also repeated
the stopped readings at 75 and 300 ms. The last two used the same
[software injections](#silent-tests-with-both-streams-open) after
12 accepted feedback blocks. Physical sensing stayed connected.

| Stop cause | Event to watchdog trip | Trip to DSP stop reply | Left / right first stopped FSM reads completed after userspace observed stop |
| --- | ---: | ---: | ---: |
| Ordinary Drop | — | — | 1.52 / 6.90 ms |
| Feedback never started | XRUN 2.002 s after prepare | — | 1.43 / 7.27 ms |
| Withheld updates | 366.179 ms since last update | 2.801 ms | 1.29 / 6.67 ms |
| Repeated right-current block in validator | 0.498 ms since substitution | 3.121 ms | 1.61 / 7.05 ms |

The state machine bytes at `0x3435–36` changed from `2f 00` to
`00 00` on both devices in every trial. Analog status at `0x3076–7b`
changed from `b0 ce c5 14 1e 6b` on the left and `b0 cf c5 14 1e 6b`
on the right to `00 00 00 00 6f c0` on both. Distinct IDs remained
stable. These are empirical signatures for this boot. Sequential reads
explain the different observation times. They do not measure the
physical switch-off delay or establish a safe limit.

The withheld-update trial accepted 15 blocks and capture was still
running at playback XRUN. The repeat trial rejected block 13 and both
streams stopped. The last harness check failed because the complete
earlier kernel log was no longer an exact prefix. A separate same-boot
check verified both event sequences through feedback close, including
the expected 15 accepted blocks without failure and 12 with failure.
No extra playback was needed. The mixer checksum matched, all streams
closed, the five temporary routes and diagnostic switches were restored,
SoundWire suspended and kernel taint was zero.

The two amplifiers reached the same observed state on each watchdog
stop as on ordinary Drop. The tests did not interrupt physical feedback,
drive a nonzero signal during a fault or measure speaker terminal power.
The watchdog remains disabled. No gain, EQ or calibration change.

#### Amplifier events and unconfirmed stops

**December 20, source review and host simulation.** The pinned
WSA884x codec declares two volatile interrupt status registers at
`0x3583–84`. Its SoundWire slave operations provide status and port
preparation callbacks. The driver requests parity and bus-clash
notifications and has no codec handler for the [amplifier events
seen in the Windows driver](#windows-speaker-fault-handling).
Internal hardware responses to those events remain unknown.
Linux's hwmon read while the PA is on returns the cached die
temperature, which can still be zero before any successful sample.
That path cannot continuously measure the coil.

The private vi201220 watchdog remembers a failed DSP stop in
`watch.blocked`. The supervised bind checks it. Once all streams
close, switching off supervision skips that check on a new open.
An offline patch checks the same flag at both ordinary PCM and
compressed playback open, including with the switch off. Microphone
capture stays available. This blocks playback across the affected
AudioReach component, which could include other outputs.

In a separate [simulated register test](build-validation.md#amplifier-event-and-stop-checks),
a pending event on either amp queued one stop for the pair. The
observer left the interrupt banks untouched. After a successful
exclusive graph stop, the test checked device identity, both enable
bits, volatile operating state and pending events. It allowed one
forced clear per enable bit when a bit still read set and the other
bits agreed with the cache. A normal cached field update can skip
the write. Neither a failed check on the left nor an error clearing
gain enable prevented checking the other side or attempting PA
disable on the identified device.

**Readback has a limit.** Simulating old but mutually consistent
stopped values on either side passed the check while the simulated
PA remained enabled. No actual stale snapshot was observed on the
tablet. A blocked reopen cannot turn off a stuck amp. The experiment
did not establish event delivery, harmless status values during
normal playback, exclusive device ownership, register access during
teardown or electrical cutoff. The patch and register test remain
offline. No interrupt mask, acknowledgment or reset was changed.

#### Matching the DSP reply to the current stop

**December 20, host simulation.** The reopen check above depends on
the driver recognizing a failed stop. The diagnostic kernel sends
graph management commands with token zero. The shared command waiter
matches the command number. Serializing requests leaves a gap if an
earlier reply arrives after its timeout.

In the [reply replay test](build-validation.md#supervised-stop-reply-tests),
the feedback graph timed out. Its delayed success arrived during
the playback stop, which received no reply of its own. The driver
reported success and permitted playback to reopen. Checking the
stored failure flag alone made no difference. A duplicate success
from an earlier playback stop had the same effect.

A private change gives each supervised playback stop its own token.
Only the first matching reply can finish that request. With the
reopen check also in place, either delayed reply alone left both
playback interfaces blocked after close. A valid current success
after a stale reply still permitted a fresh open. No delayed DSP
reply has been observed on the PZ13. The real DSP must echo the
token and endpoint fields for this to work. A matched reply alone
cannot establish that either amplifier stopped driving its speaker.

#### Losing the playback start reply

**December 20, host simulation.** Linux counts a graph start only
after the DSP acknowledges it. The playback driver also waits for
that reply before arming the watchdog and setting its stream state.
If the DSP starts and the reply disappears, both counts still look
idle. In the [startup replay](build-validation.md#supervised-playback-startup),
the original driver returned a timeout. Close skipped the explicit
graph stop and fragment cleanup. A new playback open succeeded.
Matching only stop replies left the same gap.

The revised private driver matches the request number and command
for supervised playback prepare, start and stop. After an unconfirmed
start it requests a separate stop before returning the original error,
provided no other counted owner is visible. It releases the fragment
descriptors and blocks playback on that component even if the cleanup
stop succeeds. A delayed start could otherwise arrive after cleanup.
This conservative choice can leave audio unavailable after a transient
failure. A setup error before start requires a fresh open but does
not by itself block the component.

**Unresolved failure.** When the mock ignored the cleanup stop, its
graph remained active even though Linux refused further playback.
No audio samples were submitted. The test did not model what final
graph destruction does on the DSP. It establishes neither continued
sound nor electrical cutoff. Independent amplifier shutdown remains
an open question. We have no evidence of this lost reply on the tablet.

#### A second mute before SoundWire

**December 20.** Both speaker outputs in the board description
come from the Qualcomm WSA macro. Its RX0, RX1 and two MIX
digital mute controls use bit 4 of the corresponding path
registers. While the macro is active, its driver uses local MMIO
to update them. This is a candidate for reducing the input signal
while amplifier writes or DSP graph stops are pending. The
amplifier enables, feedback and clock votes are separate.

The [power-up replay](build-validation.md#speaker-digital-mute-on-the-qualcomm-macro)
found that normal route activation can undo all four mutes.
A fault response would need to prevent both route reactivation
and mixer unmute while the fault is latched. The replay assumed
serialized operations and an active clock domain. It did not
cover concurrent power loss, ALSA state restoration on a new
boot or physical attenuation. Even a silent input cannot
establish that the amplifier has turned off.

#### Windows digital mute and amplifier disable

**December 22, static check of the same Windows codec image.** The
state-2 teardown branch for speaker paths 7 and 8 requests digital mute
before either PA disable. This adds a step upstream of the
[codec off block](#amplifier-enable-and-watchdog-order).

* The first dispatch passes event `0x1a` and phase 1. The handler skips
  paths whose user count exceeds one. On paths 7 and 8 it requests
  mask `0x10`, shift 4 and value 1 at `0x2400` and `0x2480` respectively.
  After removing the macro base these match the primary RX0 and RX1
  [PGA mute fields](https://codebrowser.dev/linux/linux/sound/soc/codecs/lpass-wsa-macro.c.html#88).
  This establishes no matching write to either MIX path.
* The caller saves that result and continues even on error. Event 2
  decrements nonzero path counts. Only transitions to zero select
  the corresponding amplifier objects. The two callbacks use operation
  2 at table offset `0x28`. The selected off block requests PA disable,
  then interrupt masks, interrupt acknowledgments and Class H disable.
  A separate bitmask dispatch can call both off callbacks directly.
  An earlier primary mute cannot be assumed on every stop.
* Device selector `0x40000005` selects the table whose setup clears
  PA state-machine bypass control and requests minimum gain code 14.
  Direct writes of `0x0a` and `0x08` at `0x3433` and `0x3434` belong
  to the other selector's setup. The selected setup and on/off blocks
  showed no direct request at either timer address or at gain ramp
  control `0x34b8`. The minimum code does not give a ramp duration.

Checked the instruction words against the local image, both dispatch
tables, the two path indices, the masked update and the six direct
off requests. The pinned Linux WSA macro has route and mixer controls
but no stream mute callback. The [amplifier callback](https://codebrowser.dev/linux/linux/sound/soc/codecs/wsa884x.c.html#1804)
controls gain selection and PA enable. Nothing in the Windows order
establishes that zeros reached the terminals for any minimum interval.
The [motion comparison](build-validation.md#mechanical-damping-and-the-stop-transient)
therefore assumes no time for an electrical brake. No driver was
loaded and no shutdown was induced for this check.

#### Can two impedance points establish damping?

**December 22, offline.** The five earlier 800 and 1,200 Hz checks
agree on the ratio of impedance magnitudes to within 1.4% per side.
That still leaves uncertainty in mechanical damping. Used the
[corrected return order](#feedback-transport-on-vitop1219) and
subtracted the record's series inductance and parallel L/R branch.
Following the [mechanical impedance model](https://docs.klippel.de/db-lab/latest/transducer-parameter-identification/fastlsi/fastlsi.html#frequency-domain-representation),
fit the residual to `R + H / (1 + j*(f/f0 - f0/f)/(2*z))`. Here R
includes the trace, H is the motional peak and z the damping ratio.
At both points `u = real(residual) - R` must give the same
`H = u + imag(residual)²/u`. Solve for positive u, then fit
`-imag(residual)/u = A*f - B/f` for positive A and B.
Use `f0 = sqrt(B/A)` and `z = 1/(2*sqrt(A*B))`.

| TOP_CFG1 = 3, assumed relative delay correction before subtraction | Left f0 | Left z | Right f0 | Right z |
| --- | ---: | ---: | ---: | ---: |
| Zero | 506 Hz | 0.167 | 543 Hz | 0.158 |
| Advance voltage by 10 µs | 682 Hz | 0.063 | 708 Hz | 0.056 |

Both reproduce both complex observations. The second fit is a
counterexample, **not evidence of a delay**. It also requires much
lower force factor squared per moving mass than the records imply.
No correction gave z of 0.161–0.168 left and 0.141–0.167 right
across the five runs. Neither fit establishes a minimum during
large excursions or power loss.

For a follow-up, normalize complex impedance to 800 Hz. Checked
predictions for the five runs with delay corrections from −12 to
+12 µs in 0.1 µs steps, ratio multipliers 0.97, 1 and 1.03, and
electrical branch multipliers 0.9, 1 and 1.1. For fits with
`0 < z ≤ 0.076` versus `0.10 ≤ z ≤ 0.20`, the 550 Hz magnitude
ranges were separated by at least 0.06 on both sides and 650 Hz
phase by over 5°. Compare both against fresh 800 and 1,200 Hz
controls. These are sensitivity cases with a gap between groups,
not tolerances or a decision rule for enabling protection.

Even perfect impedance data would leave a scale ambiguity. Multiplying
force factor by a positive factor and mass, mechanical resistance and
stiffness by its square preserves electrical impedance but changes
motion for the same current inversely with that factor. Kept the
[passive comparison](build-validation.md#separating-supply-and-motion-cuts)
at zero assumed minimum damping. No new tones or hardware changes.

#### Speaker identity after a SoundWire reconnect

**December 20, virx1220.** On this boot the left amplifier (unique ID
0) had device number 2 and the right (ID 1) had number 1. Both sysfs
status files said `Attached` while the controller and both codecs
were runtime suspended. The available log showed initial attachment
only. There was no driver unbind or physical reset in this check.

The sysfs files return the SoundWire core's last status and device
number. Reading them does not send a new PING. The pinned Qualcomm
controller has no `read_ping_status` callback. Even a fresh loss of
bus communication could have several causes and would not establish
that the speaker terminals stopped carrying power.

The [reconnect test](build-validation.md#soundwire-address-reuse-on-reconnect)
exposed a separate risk. A disconnected codec can keep its old device
number internally while sysfs displays `N/A`. If its peer returns first
at that number, the core can initialize the wrong codec and send its
cached amplifier enable to the returning chip. By the time both devices
are back, their names and numbers can look correct.

The controller also skips enumeration when the attachment bits
have not changed. Sampling hardware identities helped in simulation
when the chips exchanged addresses between interrupts. It missed a
reset that preserved both identities. The cached enable could then
prevent a new unmute write. Neither failure has been observed on the
tablet. The pending mute test rejects changed boot-specific numbers
and new attachment events. This can flag a disrupted measurement,
but cannot detect every silent reset.

In the [paired startup replay](build-validation.md#soundwire-address-reuse-on-reconnect),
checking both codecs before either unmute caught a reset even when
the address and the cached PA enable still matched. The SoundWire
core sets bits 0 and 1 of `SDW_SCP_INTMASK1` for this codec. The
WSA884x initialization table sets `BOP2_PROG` to `0x66` and
`CDC_SPK_DSM_A3_0` to `0xf3`. The driver's corresponding defaults
are `0x44` and `0xab`. These are candidate indicators of lost
configuration. Actual reset values and retention remain unmeasured.

The two codec bytes are cacheable. Ordinary regmap reads can report
old values. The SoundWire slave register dump wakes the device and
only covers standard registers. The debugfs command interface taints
the kernel even for reads. A future driver check would need fresh
reads on the active bus with stable address ownership. Even matching
bytes cannot confirm the watchdog is armed or all limits are intact.

**December 20, idle tablet on virx1220.** Both devices reported
suspended, cache-only and dirty, with cache bypass off. Both caches
contained the two initialization bytes above, PA and PDM watchdog
controls at zero and gain control `0x3a`. The gain default is `0x04`.
Both COMP switches were on. No stream was opened. The driver exposes
separate trace events for cache hits and successful register reads.
Neither the cached values nor an acknowledged write establishes what
the amplifier retained.

The [paired trigger test](build-validation.md#speaker-configuration-before-unmute)
found that comparing the entire gain byte against a fresh read already
caught the modeled full reset at this setting. The extra reads mattered
for partial failures. The tablet exposed two playback PCMs with one
substream each. Only MultiMedia2 was routed to the speakers, consistent
with the installed UCM profile. Multiple applications mixed by PipeWire
on this output do not exercise the two-frontend case in the test.

The [proposed active reader](build-validation.md#active-speaker-readback)
would let a diagnostic kernel compare the two configuration bytes
and watchdog state with the cache during a steady playback interval.
Each observation adds ten bus reads per speaker. The reader does
not run in the trigger path or block playback on a mismatch.

#### Can Linux shut down both speakers without the audio DSP?

**December 20, board review and host simulation.** The most promising
line is also a poor candidate for an automatic reset pulse. The
[board source](../kernel/dts/x1p42100-asus-proart-pz13.dts) gives
only the left WSA884x codec an active-low powerdown GPIO on LPASS
pin 12. The Windows codec description lists one GPIO. The wiring to
both physical amplifiers is inferred. Linux deasserts the line at
probe and registers a powerdown action for device cleanup. Calling
that action on the right codec alone does nothing. Both listed
regulators are always on in the board description. The 1.8 V supply
also serves touch and wireless, so cutting it would affect other devices.

The GPIO data path uses local register accesses. Its clock setup can
still depend on the DSP. In the pinned `hamoa.dtsi`, the pin controller
and WSA macro share the LPASS macro and digital codec clock votes.
An earlier tablet clock summary on k54b listed both consumers and
six prepare references per clock. It does not give the reference
counts at a later playback failure.

With both clocks already prepared, the [host replay](build-validation.md#speaker-shutdown-line-and-cache-replay)
needed no new DSP request. Starting with neither prepared can require
two sequential resource requests, each with a five-second timeout.
The clock helper logs individual errors and the PM resume routine can
still return success. Keeping references from before playback avoided
new requests in the model. It could not preserve access across a
simulated loss of the underlying hardware clock domain.

**A low input alone is ambiguous.** If an inaccessible controller
returned zeros, the active-low input appeared asserted even with the
modeled pin still high. Checking output direction caught that case.
A stale output-enable bit alongside a zero input defeated both checks.
Actual behavior with missing clocks is unknown. No such register
access was attempted on the tablet.

**Releasing the line has a separate hazard.** A disconnect marks the
codec cache dirty. On reattachment the driver synchronizes it before
initialization. A cached amplifier enable of one was written back
in the model. Muting only the cache produced the opposite problem
when the simulated chip retained its state. Zero is the reset default,
so synchronization skipped the write and the amplifier stayed enabled.
Both behaviors also occurred on runtime resume.

A bench-only check forced the PA enable low and read the device
before allowing cache synchronization after a fault. It prevented
replay with a working bus. A lost write with false zero readback
still passed. An automatic release would need independent evidence
that both speakers stopped and that neither can restart from old
state. No GPIO, regulator or amplifier setting was changed.

**December 22 follow-up.** The [board comment](../kernel/dts/x1p42100-asus-proart-pz13.dts)
attributing the early two-consumer failure to an unresolved software
node is a hypothesis. In a [VM using the pinned core](build-validation.md#shared-speaker-reset-and-the-gpio-proxy)
the provider was already present. Loading the stock GPIO sharing
module alone resolved deferred probe. The failing boot's module
availability is unknown. Image74 exposes that module on disk but uses
a single GPIO owner, so the speaker line does not need a proxy there.

#### Independent speaker power measurements

**December 20, vird1220.** The two SoundWire devices each exposed
one temperature input and no current or voltage channel through
hwmon. The driver's temperature path returns a stored value during
playback. Neither that value nor the voltage and current feedback
sent over SoundWire provides an independent check if the same
amplifier or transport is faulty.

Read the device links and input labels without sampling the sensors.
Both speakers were listed as consumers of `vreg_l12b_1p2` and
`vreg_l15b_1p8`. The latter also listed a HID device and the wireless
power controller. The 1.2 V connection is an assumption in the board
source, so the consumer links alone cannot establish physical wiring.
In the pinned kernel, `requested_microamps_show()` in
`drivers/regulator/core.c` sums the load requests of enabled
consumers. It cannot tell whether current is still flowing.

The tablet had one IIO device, `spmi-adc5-gen3`, with 15 temperature
inputs and one voltage input. Two saved Qualcomm ADC configurations
were byte-identical. The following selector values appeared next
to the named factory records and matched the low byte of the live
Linux channel numbers. The seven system temperature selectors also
matched in the second factory table.

| Factory label | Selector | Linux label | Linux channel |
| --- | --- | --- | --- |
| VPH_PWR | 0x8e | pm8550_vph_pwr | 398 |
| SYS_THERM1, SYS_THERM2 | 0x4a, 0x4b | pm8550_gpio_01, pm8550_gpio_02 | 330, 331 |
| SYS_THERM3 through SYS_THERM7 | 0x44 through 0x48 | pm8550_therm_2 through pm8550_therm_6 | 324 through 328 |

This comparison uses `qcom-adc5-gen3.h` and `hamoa-pmics.dtsi`
from the pinned source. A matching selector does not locate a
thermistor on the board. The voltage channel measures a common
supply. The named ACPI audio test method `AMW1.AUAT` only emits
an invalid-argument debug message. No ACPI method was invoked.

None of these interfaces can resolve the [stale status cases](build-validation.md#retained-speaker-enable-during-restart).
Keep shutdown unconfirmed when the bus cannot be trusted. The
missing evidence is a time-aligned measurement of each amplifier's
output voltage and current under a known load. A microphone can
check audible output, but silent input can also leave an enabled
amplifier quiet.

#### Amplifier status around a normal stereo stop

**December 20, one silent run on the private vi201220 boot.**
Both amplifiers showed clear interrupt status and PA state machine
error bytes in all 14 observations. On each side the observer checked
the device identity before and after reading the registers. It made
no register writes. Sensing and the diagnostic watchdog remained off.

| Phase | Samples per side | PA state bytes | Last two analog status bytes |
| --- | ---: | --- | --- |
| Prepared before first write | 1 | `00 00` | `6f c0` |
| Playing digital silence | 3 | `2f 00` | `1e 6b` |
| After Drop with the handle open | 3 | `00 00` | `6f c0` |

ALSA accepted 96,000 stereo frames at 48 kHz. Drop discarded any
queued frames after 1.9305 s of writes. The first left and right
observations finished 9.20 and 18.05 ms after Drop returned. Those
times include sequential userspace reads. They cannot measure the
electrical cutoff delay. Keep this polling out of the 20 ms feedback
callback. Both devices returned to runtime suspend after close.
Mixer, switch and EQ checks matched the baseline.

The [offline replay](build-validation.md#silent-stereo-stop-replay)
required an active phase on each side. Prepared and stopped readings
were identical, so even a correct phase sequence cannot exclude stale
data. This sample establishes a quiet baseline only. Fault delivery,
brief events between reads and status during loaded playback remain open.

#### SoundWire retries and false zero readings

**December 20, driver source and simulation.** A zero interrupt byte
can mean no pending event. It can also come from an invalid transaction
in the following model. The pinned Qualcomm controller driver cycles
read IDs from 1 through 14 and then 0. It ignores a timeout waiting for
a command slot on reads. After a reply with the wrong ID, it flushes
the queue and issues the same request again, then reads the data register
without waiting for a reply. If an empty queue returns an all-zero word,
the ID matches when the request ID is zero.

The [review patch](../patches/42-soundwire-qcom-validate-read-retries.patch)
checks for command space and available data on every attempt. It leaves
the caller's byte untouched on failure. An interrupt can flush the queue
between the availability check and the data read. A second simulation
showed that waiting alone still missed this case. Using read IDs 1–14
rejects a zero word while accepting a zero byte tagged with the expected
ID. Write IDs are unchanged.

The first draft reused the same ID after a mismatch. In a further
simulation a late zero byte from the first attempt arrived after
the flush, when a fault bit was pending. It still looked like a
successful retry. The revised draft assigns a new ID to every
submission. A late byte from the preceding attempt then triggers
another retry or a read failure. A failed read leaves the amplifier
state unknown.

The [host tests](build-validation.md#soundwire-read-retry-tests) model
empty reads returning zero. The [diagnostic boot log](#soundwire-register-dumps-and-underflows)
contains underflow warnings. It does not identify an empty read in
the retry path or say what value an empty FIFO returns.
The shorter ID cycle can match a stale reply after 14 submissions,
including retries. This
change cannot detect a plausible stale word bearing the expected ID or
prove that either speaker stopped. The shared controller code also
serves other SoundWire links. The build series remains unchanged.

#### SoundWire register dumps and underflows

**December 20, virx1220, existing log only.** The speaker controller
reports the v2.0.0 device-tree compatible. All nine runtime resume
intervals with feedback setup logged read FIFO underflows. Three
other resume intervals logged none. There were 120 printed warnings
and 30 suppressed interrupt-handler messages. Rate limiting can
report suppression in a later interval.

The observer read the controller's `qualcomm-registers` debugfs file
to confirm port routing. The Qualcomm driver's `swrm_reg_show()` walks
every four-byte offset through 0x50ac, including the EE1 reply FIFO
at 0x5040. The file is one record. With the tablet's 4 KiB page size,
the kernel retries the whole record as the buffer doubles. The
[replay](build-validation.md#soundwire-register-dumps-and-interrupts)
reached the FIFO six times per dump. Seven completed sequences with
three dumps and two interrupted sequences with two dumps predict
150 accesses. That matches the combined count if every suppressed
message was an underflow. No individual read was traced.

This makes the observer a likely source of the warnings. The old
checks could pass despite them. They measured DSP samples but cannot
certify error-free SoundWire control traffic. The revised observer
uses the existing per-port write readbacks, rejects controller errors
and avoids the dump. A new run is needed to establish whether the
warnings disappear. [Review patch 45](../patches/45-soundwire-qcom-skip-reply-fifos.patch)
separately excludes the reply addresses from the debugfs walk.

There is a second gap in error reporting. The [v2.0.0 handler](https://lkml.iu.edu/hypermail/linux/kernel/2307.3/07491.html)
uses bit 19 for ignored commands. The pinned driver enables and scans
only bits 0–16. [Review patch 46](../patches/46-soundwire-qcom-enable-command-ignored.patch)
exposes that event on hardware version 2.0.0. The handler waits
3.5 ms before clearing the interrupt. Its cost under repeated errors
needs testing. The event cannot identify a particular amplifier write.

#### Checking both speaker responses before playback

**December 19, offline only.** Changing noise in four inputs can
satisfy the initial freshness check. A more useful bench check asks
whether both voltage and current follow a known signal on the intended
speaker. It cannot establish whether the factory model is receiving
[excursion records](#factory-thermal-and-excursion-controls-in-emulation).

Modeled the first four [isolated pulses](#matching-quiet-pulses-to-feedback-on-viwatch1219-stall)
in order, left 800 Hz, right 1,200 Hz, left 1,200 Hz and right 800 Hz.
Required quiet before, between and after the pulses. Scored only
sustained, individually acknowledged playback periods. Examined a
40 ms window ending 30 ms before the end of the feedback block to
avoid the release ramp. The other speaker had to stay below or at
8 counts AC RMS in each lane in this window and the last 40 ms.

At this specific 96-count playback peak, required 50–70 counts peak
on voltage, 35–55 on current, voltage/current amplitude ratio about
1.10–1.55, positive covariance and at least 90% of each lane's AC
energy at the expected frequency. These are provisional thresholds
from one tablet. They are unsuitable for ordinary audio. The VM
stopped playback on success as well as failure. No selectable mode
was added to the tablet and the driver generates no test signal.

The [VM and timing tests](build-validation.md#december-19-2026-speaker-response-check)
caught swapped speakers, exchanged voltage and current, and inversion
of current alone. Inverting **both** signals together passed every
modeled timing case. This checks relative polarity only. A matching
response does not prove absolute calibration, continuous feedback
after the test, physical mute under load or safe speaker travel.

#### Watchdog stop during quiet playback

**December 19, viwatch1219-cut, one watched boot.** The PZ13 stopped
quiet playback on a simulated loss indication while a second tone was
queued. Both amplifiers reached their previously observed stopped state
in all four tests. An independent MacBook microphone did not detect the
queued tone in either repeat. This tests the stop path after a decision
to stop. It leaves detection of real sensor failures under load open.

The [diagnostic kernel](build-validation.md#december-19-2026-quiet-playback-cutoff)
allowed only the selected speaker's fixed pattern in these two modes.
Each needed separate arming while idle. The tablet played signed
16-bit PCM directly at 48 kHz with a peak of 96 counts in slot 0 or 2.
The other slots stayed zero. Required six consecutive quiet feedback
blocks before the reference. Used the [ordinary Stop pattern](#queued-audio-after-an-ordinary-playback-stop)
with integer ramps. On playback completion 141, during the 800 Hz
tone, the test signaled a loss directly to the watchdog. Physical
feedback stayed connected. The driver had accepted 17 feedback blocks
in every case and reported no failure at the trigger.

All four applications of the test submitted **147 periods**, leaving
six 20 ms periods outstanding at the trip. That includes the first
60 ms of the scheduled 80 ms, 1,200 Hz marker beginning 60 ms after
the intended stop. The initial left harness expected 148 submissions
and exited early after reading the amplifiers. The driver reported
51 muted and 96 checked periods. The remaining trials reported 50
and 97. The first right microphone analysis could not establish the
required signal margin. Its result is inconclusive.

| Trial | Trip to DSP stop reply | First stopped FSM reads, left / right | Acoustic result |
| --- | ---: | ---: | --- |
| Left | 2.976 ms | 1.35 / 7.20 ms | Original marker window partly outside the submitted signal |
| Right | 3.220 ms | 1.48 / 6.96 ms | Inconclusive |
| Left repeat | 3.028 ms | 1.56 / 6.96 ms | Marker 35.99 dB below reference |
| Right repeat | 3.062 ms | 1.51 / 6.91 ms | Marker 46.28 dB below reference |

The register times are read completions relative to userspace observing
playback XRUN. The reads ran sequentially. Both `2f 00` state pairs
became `00 00` and remained there at a second read over 200 ms later,
with both handles open. Analog status at stop matched the [silent
tests](#amplifier-status-during-silent-watchdog-stops). During playback
`PA_STATUS1` at `0x3077` ranged from `cd` to `cf`. An offline assertion
expecting a single value per amplifier failed. The two reads on each
side within each trial agreed. Do not require a fixed active value.

For both repeats, aligned using only the two pre-stop tones. Compared
the 1,200 Hz component over 15–45 ms of each pulse, fitting entirely
inside the submitted marker. Required both pre-stop components to be
at least 18.1 dB above the median of ten local background windows and
the marker to be more than 18 dB below the reference. The 30 ms
measurements gave reference / primary margins of 38.06 / 29.49 dB
on the left and 35.37 / 38.11 dB on the right. The shorter 10 ms
estimator was inconclusive on the left repeat. Only measurements
were retained. The clocks were independent. The marker comparison
cannot establish an exact physical cutoff time or exclude a short
transient outside the analysis window.

During the repeats, the largest 10 ms electrical peaks at the test
frequencies were 59.54–60.20 counts for driven voltage and 44.34–49.76
for current. The opposite side stayed below one count. Three trials
rejected a later feedback block after playback had stopped. The first
left trial closed without that error. Treat missing feedback after
shutdown as unavailable, never as evidence of silence. A DSP readiness
query timed out during boot before testing. No stop timed out.

The original one-shot slot was restored and verified before playback.
Image74 remained the default. All routes and switches were restored,
the full mixer checksum matched, all PCMs closed, SoundWire suspended
and kernel taint stayed zero. Gain, amplifier limits, EQ and calibration
were unchanged. The watchdog remains disabled.

### Audio paths that need separate fixes

The initial investigation used source, existing logs and mock checks.
During a subsequent audio-enabled boot of B, the speaker sink opened
MultiMedia2 at 48 kHz. A one-second low-level stereo sample advanced the
hardware pointer on the four-channel device, and PipeWire exited cleanly.
The startup MultiMedia1 routing error and APM readiness timeout remained.
No acoustic output or microphone capture was verified.

1. **Missing HiFi profile.** Two session managers can contend for the same
   PCM during UCM probing. The [PipeWire 1.6.2 candidate](../userspace/README.md)
   retries a transient busy result. The mic1219 boot confirmed loading
   without observed contention. Preserve logged-out access and check both profiles over multiple
   logins. Record busy errors separately from DSP failures.
2. **SoundWire.** SWR0 is level-high in `hamoa.dtsi`, while
   `drivers/soundwire/qcom.c:1718` asks for rising edge. Removal can drop
   the clock with runtime PM still active. Resume can proceed past clock
   enable failure and suspend can gate the clock under an IRQ thread.
   Compare [X1 rebind fixes](https://lists.openwall.net/linux-kernel/2026/12/01/2636),
   [IRQ synchronization](https://lkml.iu.edu/2610.1/02715.html) and
   [clock error handling](https://lore-kernel.gnuweeb.org/linux-sound/sashiko-outbox-239980%40kernel.org/T/).
   The [December 14 controller state-loss proposal](https://lkml.iu.edu/2612.1/17531.html)
   adds a separate check for a cleared enable bit in `SWRM_COMP_CFG`
   after LPASS collapse. The local clock-stop branch assumes retained state.
   Test both retained and lost state, including pin configuration and codec
   cache restoration. This mechanism concerns ADSP restart, distinct from
   the two CDSP assertions.
   Model interrupts in flight, failed clock enable, enumeration timeout
   and remove while suspended. Check rollback for each path.
3. **Graph ownership.** In `sound/soc/qcom/qdsp6/q6apm.c:49–94,126–141`
   inspect publication before reference initialization, lookup versus final
   put and graph-command error handling. A failed open must not leave a
   cache hit. Compare [reference handling](https://lists.openwall.net/linux-kernel/2026/06/17/1757)
   and [PCM-open cleanup](https://lore-kernel.gnuweeb.org/linux-sound/179406080772.3424803.5454336014051919262.b4-ty@b4/T/).
   For `topology.c:1205–1228,1279–1286`, connect B then disable unrelated
   A feeding the same destination. Verify B survives and the sized and
   emitted link counts agree. A boot-time APM timeout appeared on both
   builds. The duplicate-graph symptom has no confirmed single cause.
4. **Third microphone.** The board source assumes three VA DMICs.
   Compare the [factory TX route](#factory-microphone-routing) first.
   The previous AudioReach mapper produced masks 15, 0, 3 for 4→3→2.
   The aggregate now gives 15, 7, 3 and retains front-left for mono.
   VA reports the population of its slot mask so repeated mixer writes
   cannot inflate or underflow a separate count. [Native capture](#microphone-validation-on-mic1219)
   passed with these changes on mic1219.
   Compare [multichannel work](https://lore-kernel.gnuweeb.org/linux-sound/20261026082534.986449-1-zhangfei.gao%40oss.qualcomm.com/T/)
   and validate actual VA slots, topology, bias and UCM. The missing
   three-channel mask cannot explain the silent four-channel slots.
5. **Speaker protection.** Keep the existing conservative gain limit and
   routing. Review [WSA88xx protection work](https://kernelthread.org/t/20261216080323.19893-1-srinivas.kandagatla%40oss.qualcomm.com)
   only with verified board feedback wiring, calibration and topology.
   SoundWire attachment alone cannot establish output quality or protection.

For rotation and brightness, verify the board-specific writable registry,
light sensor type, proxy readiness and tablet switch in that order. Check
all four orientations and compare light readings to a known reference.
A running sensor service or FastRPC endpoint does not validate calibration
or NPU acceleration. Require a supported inference runtime, a known-output
model and proof of accelerator execution independent of CPU fallback.

## Cameras and video

### Desktop camera discovery

On the installed Ubuntu session after both AO wakes, PipeWire 1.6.2 listed
the front OV5675 and rear OV13858 but advertised no formats on either
source. Both failed to negotiate 640×480. Direct libcamera 0.7 streams
at 1280×960 delivered 105 distinct frames each at about 29.95 fps.
This resolution is absent from the later PipeWire format lists, so the
640×480 failure is the useful control.

The user manager lingered across logins. Both services reported that
libcamera could not open a DMA buffer provider at startup. The software
ISP disabled debayering. The system DMA heaps were root-only. The seat
granted the logged-in user access to `/dev/udmabuf`. A fresh isolated
PipeWire process returned 152 front and 196 rear format entries. Restarting
discovery after login also restored 640×480 streaming in the live desktop.

The [user configuration](../userspace/README.md#pz13-cameras-at-graphical-login)
moves video discovery into a separate graphical session instance. The
first trial rolled back when standalone `/usr/bin/test` rejected the
device despite an effective user ACL. The final condition checks an
actual open. It passed for the seat-authorized buffer device and failed
for a restricted heap. The two ALSA nodes were unchanged. Stopping and
starting only the camera profile removed and restored both sources
without restarting the main manager. A full logout and fresh login
remain to be checked.

The final PipeWire test opened the rear then front camera at 1280×720.
Each delivered 105 distinct frames at 29.95 fps. Frames were processed
in memory and discarded. Both sensors and the ISP returned to runtime
suspend. The first sample on each stream was saturated and analogue
gain reached the reported maximum on both by the end. Lighting was
uncontrolled. Color quality and app-specific portal access remain open.
The rear driver lacked selection rectangles. The lens offered an absolute
position control from 0 to 1023. No optical movement was tested.

### Factory camera calibration

The [ASUS HT5306QA download](https://www.asus.com/laptops/for-creators/proart/proart-pz13-ht5306/helpdesk_download/?model2Name=HT5306QA)
for Qualcomm V1.311.7800.0 matched the published SHA-256. The three sensor
drivers, module descriptions and sensor tuning files matched the archived
Windows copies from this tablet byte for byte. The descriptions and tuning
tables were readable without executing the installer.

The OV13858 description maps two white-balance records, two lens-shading
tables and a focus record in the rear module's 8 KiB EEPROM. In a read-only
copy from one unit, all five stored checksums matched `sum(bytes) % 255 + 1`.
Interpreting the first two ratios as R/G and B/G with a scale of 1023 put
both within 3% of the corresponding 5000 K and 2850 K tuning references.
The OV5675 has separate white-balance references but its corresponding
`sensorCalV1` fields contain defaults.

Each rear shading table has four planes of 221 samples. A 17×13 layout
puts the peak at the center in all eight planes. In every plane the mean
absolute change between rows is about four times smaller at a width of
17 samples than at 13. Inverting the normalized
values would imply corner gains of 4.3× to 5.3×. Verify the geometry,
channel order and correction direction with uniformly lit raw frames
at fixed exposure and gain. The 17×17 format in a [libcamera proposal for
another OV13858 module](https://patchwork.libcamera.org/patch/28886/)
would clip gains above 3.98×. Compare neutral and color patches under
daylight and warm light before enabling corrections. In a previous mixed
light test, applying the vendor color matrix alone moved a rear neutral
patch's B/G from 0.971 to 1.127, farther from unity.

### Rear camera measurements on AO

On December 19, the OV13858 streamed packed GRBG10 at 2112×1188. With
exposure fixed at 3206 lines and digital gain at 1024, the following
green-channel samples show the response in one stationary indoor scene.
Each reading averages three frames after discarding eight settling frames.
Subtract 64 from the 10-bit samples before comparing signal levels.

| Analogue gain code | Mean signal above black |
| ---: | ---: |
| 512 | 11.0 |
| 1024 | 22.9 |
| 1536 | 33.4 |
| 1984 | 42.7 |
| 2047 | 42.7 |
| 2048 | 22.9 |
| 4095 | 42.7 |
| 8191 | 42.7 |
| 1984 repeated | 42.6 |

This corroborates the [proposed OV13858 gain cap](https://lists.openwall.net/linux-kernel/2026/10/02/782).
Use 1984 (15.5×) as the ceiling in manual trials. A cap avoids the drop
at 2048 but cannot increase peak sensitivity. The AO driver still reports
8191, which the live desktop stream reached.

The existing DW9714 driver moved the lens optically. With exposure and
gain fixed, the RMS horizontal green difference in a textured region
rose from 1.61 at position 0 to 2.59 at 264, then fell to 1.20 at 496.
The reverse sweep measured 2.58 at 264 and 1.63 at 0. A finer sweep
peaked at 276. This supports trying 268 for a similar subject distance.
It does not establish a universal focus setting or continuous autofocus.

Two separate PipeWire stream starts tested an in-memory helper that
watched only the rear source. At full exposure and high gain it set
gamma 3.1 and contrast 0.94, with focus at 268. Both measured 87.3 mean
8-bit luma in a scaled preview. Restoring gamma 2.2, contrast 1.0 and
focus 0 measured 52.8. Gamma reset on reopening, so it must be applied
per stream. Colored noise remained in dark areas. The helper exited and
both camera sensors returned to runtime suspend.

A separate experiment combined ten stationary frames at gain 1984,
used the mean of the four shading planes with partial correction and
applied a smooth highlight roll-off. The 1056×594 result showed clearer
shadow detail. This was a still-image experiment in tablet memory with
reduced previews for visual review. Motion, daylight, skin tones and
absolute color accuracy remain untested. No camera defaults changed.

### Native rear camera profile

On December 19, direct GStreamer streams on AO used the same temporary
[libcamera build](../userspace/README.md#camera-tuning) in a stationary
indoor scene. The control used the tablet's existing `ov13858.yaml`.
The candidate selected the PZ13 profile using the camera ID, sensor and
actuator. Both used the same first-frame initialization fix.

| 1280×720 stream | Existing tuning | PZ13 profile |
|---|---:|---:|
| Mean 8-bit luma over the last 15 reduced frames | 50.42 | 88.54 |
| Final analogue gain code | 8191 | 1984 |
| Final focus position | 0 | 268 |
| Shadow patch RMS channel differences (R−G, B−G) | 9.46, 10.22 | 1.94, 2.09 |

The candidate delivered 29.95 fps. It scanned 268, 312 and 368, returned
to 268 and restored 0 on close. Explicit gamma 2.35 and contrast 1.0
produced mean luma 57.93. Both sensors returned to runtime suspend.
The original prototype's white first frame disappeared after seeding
the processing parameters before queuing work.

The EGL shader reconstructs packed RAW10 low bits and reduces color near
black. The channel differences are from one 35×29 region in a 768×432
preview. Desaturation itself reduces these values and can mute genuine
color. This comparison measures the combined profile effect. It cannot
establish color accuracy, performance in daylight or moving-subject focus.
The candidate was never installed. No RAW frames were retained.

### Native front camera profile

On December 19, the fixed-focus OV5675 reached its 2016-line exposure
limit in dim indoor light. The [test profile](../userspace/pz13-ov5675.yaml)
kept the measured black level and the vendor's 15.5× analogue limit.
Digital gain stayed at unity. The front driver already bounds the analogue
code at 2047. No front kernel change was needed.

Direct GStreamer streams on AO used the same isolated final build at
1280×720. Mean luma covers the last 15 frames scaled to 768×432.
The last two columns show the standard deviation of channel differences
in the same 72×92 wall area on the final frame.

| Tuning | fps | 8-bit luma | R−G | B−G |
|---|---:|---:|---:|---:|
| Existing OV5675 file | 29.95 | 67.54 | 3.63 | 3.67 |
| New profile, smoothing off | 29.95 | 99.26 | 6.17 | 5.49 |
| New profile, smoothing on | 29.95 | 100.09 | 3.26 | 3.08 |

The brighter preview revealed more detail in shadows. Smoothing reduced
the added color speckling. With the profile active, explicitly requesting
gamma 2.2 and contrast 1.0 brought mean luma back to 68.71. Both sensors
returned to runtime suspend. No IR stream or illuminator was used.

This is a visual preference for one indoor scene. The subject moved between
streams. The single color matrix has no daylight or chart validation, and
the filter may soften small colored edges. CPU fallback quality and
sustained video-call power use remain untested.

### Camera quality follow-up

**Start with saved photos.** Noise remains visible in indoor front-camera
photos. The measurements above describe reduced video previews from
isolated builds. The desktop Camera app still used the installed libraries.
The earlier RAW frames were discarded. A brighter preview alone cannot
establish a better saved photo.

1. **Trace capture from sensor to file.** Identify the library, profile,
   resolution and format used by Camera for preview and shutter capture.
   Check whether it saves a video frame or reconfigures the sensor. Compare
   the frame before encoding with the decoded photo at the same size and
   at full resolution. Check exposure convergence, scaling, color range,
   compression and sharpening before assigning noise to the sensor.
2. **Make comparisons repeatable.** With permission to retain samples,
   keep short stationary and moving RAW bursts privately on the tablet,
   outside the public tree. Record frame timestamps, format, stride,
   exposure, gain, white balance and rear focus. Replay identical inputs
   through each revision. Start with ordinary room light and add daylight,
   warm light and backlighting as available. Reserve a scene for a final
   check. A phone reference is useful for appearance at matched framing
   and output size. Compare stills with stills and video with video.
3. **Test stills and video separately.** For stills, align a short burst,
   average stable regions and keep a single reference frame where subjects
   move. Try exposure bracketing where highlights clip. For video, test
   motion-aware temporal noise reduction with a reset on scene changes.
   Compare both with the current single-frame filter at matched brightness.
4. **Tune both sensors.** Check white balance and color across lighting
   conditions, then adjust local contrast, shadow detail and highlight
   roll-off. Inspect skin tones, hair, text and fine color edges. Check
   front fixed-focus detail at call distance. Verify rear focus at several
   distances and [lens shading](#factory-camera-calibration) independently.
   Keep sensor settings in the profiles and processing in libcamera.

Record spatial and frame-to-frame noise in flat areas, detail loss,
clipping, motion trails and shutter delay. For calls, check sustained
720p near 30 fps, dropped frames, latency, power and temperature. Verify
app overrides, reopening and camera switching before replacing any
installed package.

### Infrared compatibility

Comparing the board's HM1092 mode with the [v8 sensor proposal](https://lists.openwall.net/linux-kernel/2026/10/25/622)
found 185 initialization writes in the same address order, with 182
matching values. The differences are the orientation register and
the two initial exposure bytes. Check orientation and use the driver's
exposure controls on a future test. The 24 MHz, 560×360 single-lane
mode is a plausible match. This comparison excludes delays and power
sequencing.

AO advertised 10-bit monochrome on CSIPHY4, CSID0 and VFE0 RDI0 and
packed Y10P on the capture node. The empty second CCI0 bus was configured
at 1 MHz with GPIO103/104 assigned to CCI. GPIO97 and GPIO111 were
unclaimed. MCLK1 was disabled at a reported 19.2 MHz. The front and IR
module descriptions suggest shared PHY lanes in combo mode. The local
driver disables that mode. Verify routing and the supply map before
binding a sensor. No IR probe, illumination or calibration write was
performed.

### Camera driver migration

**Purwa migration.** The [camera include](../kernel/dts/pz13-camera.dtsi)
and aggregate lines 586–620 use a trimmed Hamoa model. Compare the
[November 27 Purwa CAMSS v7](https://lore-kernel.gnuweeb.org/linux-media/20261127-purwa_camss-v7-1-b28b72e05214%40oss.qualcomm.com/)
with its [December board example](https://kernelthread.org/t/20261208-hamoa_evk-v4-0-dd77cb623734%40oss.qualcomm.com).
The same compatible can hide incompatible resource descriptions.

| Resource | Local implementation | Comparison target |
| --- | --- | --- |
| CSI PHYs | Four Hamoa indices. Rear port 0, front port 3 | Physical PHYs 0 and 4 through the PHY API. Port indices 0 and 1 |
| ISP blocks | One exposed CSID/VFE pair, with extra resources in DT | One full and two lite pairs, no CSID2 |
| Interconnect and lanes | Four inherited paths and assumed stream IDs | AHB and HF MNOC paths. Reconcile stream IDs, clock order, lane numbering and endpoint graph against the new binding |

Migrate the driver, binding and DT together. Preserve the hardware CSID
index for wrapper register selection even when the resource array is compact.
Check the lite CSID clocks and Purwa camera clock rates. The pinned
`camss.c:4706,4744–4778` uses
the port as an array index and changes the lane base with the PHY API.
Validate each RGB pipeline separately and in both open orders before sharing
resources. Replace the OV5675 global deferral counter with actual provider
readiness. Keep the current streaming implementation as a comparison.

- **IR.** The [HM1092 proposal](https://lists.openwall.net/linux-kernel/2026/10/25/619)
  previously compiled in isolation. The [sensor limit](https://www.himax.com.tw/products/cmos-image-sensor/image-sensors/hm1092/)
  is 400 kHz versus 1 MHz on the unused bus. Verify supplies, clock, reset,
  lane routing and whether it shares PHY4 with the front sensor. The pinned
  CAMSS stores one CSI configuration per PHY and `camss-csiphy.c:683`
  forces combo mode off. Two endpoints alone could overwrite one another.
  Keep illumination off pending verified control and limits. Face login
  requires separate validation.
- **Rear focus and image quality.** The OEM description identifies DW9714P
  register mode, while the local driver assumes DW9714 direct mode. The
  DW9719 checked IDs and supply name also differ. The existing driver
  passed a bidirectional focus sweep in one scene. Check near and far
  subjects before changing the driver or choosing autofocus limits.
  Keep OTP data read-only. Test exposure convergence, white
  balance, lens shading and daytime color in libcamera per sensor.
- **Iris.** Board line 1800 names a generic file, while successful testing
  used the Purwa payload under that name. Record provenance and ensure the
  right payload is selected. Compare [a same-SoC firmware example](https://lists.openwall.net/linux-kernel/2026/12/01/1644).
  X1P uses HFI Gen2. `iris_hfi_gen2.c:1160` defaults to H.264 level 5.0.
  `iris_ctrls.c:1628–1636` can discard setter errors. Compare actual SPS
  level and colorimetry with requested and read-back controls using direct
  V4L2 then the same input through GStreamer. Treat application playback
  and hardware decode as separate results.

## Battery, thermal, input and storage

- **Charge thresholds.** The current system reports 75/80. The PZ13
  `pmic-glink` node lacks `charge_limit_en`, `charge_limit_end` and
  `charge_limit_delta` NVMEM references. Compare `x1-crd.dtsi:85–90` and
  `hamoa-pmics.dtsi:252–262`. The SDAM provider is enabled. The
  [threshold implementation](https://patchew.org/linux/20250917-qcom._5Fbattmgr._5Fupdate-v5-0-270ade9ffe13%40oss.qualcomm.com/20250917-qcom._5Fbattmgr._5Fupdate-v5-8-270ade9ffe13%40oss.qualcomm.com/)
  reads the parent. In `qcom_battmgr.c:733–758` a failed initial read
  returns success, including deferred probe. Distinguish absent optional
  data from errors. Compare early readback with persistent values **before**
  UPower reapplies policy. In lines 689–726 serialize the read/compute,
  transfer and cache update together. Test concurrent threshold writers
  and rejected requests in a mock.
- **Cooling and profiles.** The ASUS EC's fan method exposes speed and
  status separately. Start with read-only hwmon telemetry checked against
  natural temperature changes. Keep autonomous fan control. Verify the
  board-specific EC protocol before considering any other model's driver.
  SCMI CPU scaling under schedutil and a placeholder desktop power backend
  can coexist. Compare measured energy and sustained temperatures at fixed
  work, then determine whether a real platform profile interface exists.
- **Folio.** Both builds logged a feature-report ID mismatch for
  `0b05:1b6e`. `hid-multitouch.c:419–431,535–575` gives a
  [different ASUS folio](https://lkml.iu.edu/hypermail/linux/kernel/2609.1/10726.html)
  a mismatch quirk. Confirm the requested ID, returned length and field
  layout on this product before trusting it. Check palm rejection,
  duplicate nodes, click, jump, hotkeys, detach and resume. Distinguish
  wake from the touchpad, keyboard keys, lid, volume, pen and touchscreen.
  Verify tablet mode and switch debounce independently of compositor state.
- **Storage.** Preserve the PCIe NVMe boot path. Check AER, link state,
  controller timeouts and power use separately from GRUB file reads. The
  current SD evidence covers UHS-I SDR104. Validate SD Express only with
  a known compatible card and a read-only test. Confirm negotiated transport
  and removal before any throughput claim.

## Integration and release checks

- Early boot depends on separately supplied board firmware and the initramfs.
  Several firmware packages and UCM are held locally. Check the actual file
  selected, including uncompressed overrides, before attributing a change
  to a package update. Keep firmware, initramfs and raw evidence private.
- Image74 still shows SquashFS xattr failures. The public config enables
  xattrs. The [AppArmor and Snap gaps](firmware.md) concern two further
  interfaces. The installed package reported 2.76.3, while older research
  examined snapd 2.77.1. Check the running daemon and actual feature tree
  before porting a detector change. Preserve enforcement and test denied
  operations, prompting and ordinary application launch separately.
- No TPM class device was visible. EFI log pointers and enabled TPM core
  support cannot identify a usable transport. Verify the platform interface
  before proposing a driver. The historical USB debug shell service was
  disabled and no local TCP port 23 listener was present at inspection.
  Secure Boot and Windows protection state were not revalidated.
- Development features remain active. The public config enables the ADSP
  sleep probe, whose defaults send messages at sleep boundaries. The PMIC
  raw interface, debugfs replug, tracing and application-specific monitoring
  services deserve separate production review. A boot-time wireless capture
  unit was enabled and inactive at inspection. Do not use captured data in
  public reports. Removing diagnostic facilities must preserve any required
  sleep notification and include an independent regression check.
- Check package holds, matching external modules, and distribution hooks
  for every kernel release. Track post-wake game governor authorization,
  shutdown assertions, GPU overflows and browser codec regressions with
  separate minimal reproductions. Earlier single-application success gives
  no general compatibility guarantee.

## Evidence needed before changing the default

Keep one release, DTB, loader, initramfs and userspace manifest per comparison.
Record cold and warm boots, greeter → login, KVM present and absent, a usable
pointer and both displays updating, followed by a whole-boot error review.
Then run an attended WoW-off matrix with independent recovery, two physical
wakes on each of three fresh boots, a short repeat and a longer dwell. Measure
link and IP return, actual power residency, display updates, input, sensors
and GPU work after each return. Stop on a reset, lost device or kernel fault.
Keep sound verification separate and only in a suitable private environment.
Repeat the failing case with the prior build before claiming a regression.
This is a proposed minimum comparison, not proof of long-term reliability.
