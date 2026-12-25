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

#### Starting on the first player request

**December 23, FIVE1222, charging at the greeter.** In the previous
private graph the first player waited for 38 voltage/current packets
before asking to play. Removed that wait. Started the physical owner
only after a real player selected the private speaker sink. The timer
starts when WirePlumber creates the request, before posting it, with
the isolated session and observer already running. It ends at the
completed write of the first block containing nonzero samples.
Acoustic onset and application launch time were not measured.

The [diagnostic policy](../userspace/pz13-prime.lua) now accepts
one matching `pz13.starting` acknowledgement within the original
400 ms. It allows 800 ms total for this request. Only the subsequent
armed reply can link silence. The [post-mixer check](../userspace/pz13-paired.c)
requires aligned history, fresh readings, both coil meters caught up
and at least 100 ms on both feeds. The private writer checked the
playback position and completed the silent transfer before allowing
the observer to announce readiness. The 7.5 ms receipt limit,
80-packet clock estimate, 24 playback edges and heat handoff still
apply. The meter and clock checks overlap. This test kept the
22 ms lead on each player and started the output fade at 112 ms
into rendering instead of 144 ms. The peak stayed capped at 96
counts with the existing per-channel energy limit.

| Session | Claim (ms) | ALSA Start (ms) | Baseline (ms) | Ready announcement (ms) | First nonzero write (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Silence | 40 | 111 | 452 | 572 | — |
| Silence reopened | 40 | 99 | 437 | 559 | — |
| Quiet music | 38 | 154 | 495 | 614 | 662 |
| Quiet music reopened | 35 | 94 | 432 | 550 | 597 |

All times are cumulative from the request. The claim time includes
notification of the owner. Ready is the time just before calling
`pw-metadata`. Every baseline finished after the old deadline. All
four graphs reached readiness at block 19 instead of waiting for 24.
The first music writes were 508 and 504 ms after ALSA Start. The
earlier 544 and 533 ms observations used that same later origin.
These small trials changed several things together and cannot
attribute all the difference to the earlier release.

Both music runs wrote all 213 blocks. The three voltage checks on
each side matched the predicted position exactly on the first open
and one 8 kHz sample late on the second. The second open restored
both estimates exactly and withheld lower readings for 98 ms per
side. Both sides qualified again in block 69. Across the four opens
the oldest receipt at write completion was 6.38 ms. Both amplifiers
reported idle without errors by 19.1 ms after each drop request.
The six routes were restored and all PCMs closed after every run.
Register observations do not measure electrical cutoff.

Lua 5.4 and the stock WirePlumber file sink passed with hardware
hidden, including a 410 ms wait after the claim, missing, late,
withdrawn and stale claims, and the absolute deadline. One earlier
null-output rehearsal stopped on the relay deadline waiting for
block index 8, before any nonzero write. Its cause remains open.
The revised null-output runs passed both opens for silence and
music. The ARM64 paired and feedback tests and the Mac paired test
under address and undefined behavior sanitizers passed. No installed
audio configuration changed. The test owner and relay are private.

#### Overlapping speaker startup checks

**December 23, FIVE1222, charging at the greeter.** The
[first request tests](#starting-on-the-first-player-request) reached
the release decision with 87 or 88 voltage/current (VI) packets.
The clock already had its full 80. Started the silent graph earlier
to overlap meter warmup with the last part of clock measurement.
Kept all 24 playback transitions, both meter checks, 40 ms between
sensor launches, the 7.5 ms receipt limit and the same quiet output
limits. Notified the owner before spawning the metadata command and
removed a duplicate seat query. Still checked the active greeter
and closed PCMs immediately before setup.

The [observer](../userspace/pz13-feedback.c) validates the latest
eight packets from each stream at two points. The early check
permits silent callbacks at 55 VI and 45 supply packets. Both
streams must advance before the second check at 58 VI and 54 supply
packets or later. A failed check prevents publishing a clock origin.
Check the age again after each calculation. The thresholds describe
this VI-first setup. They have no calibration significance.

In the first private prototype, two music starts took 609 and
551 ms from the request. Replaced its threshold decisions with
`short_prime`. On the ARM64 null output the C version passed two
starts each with digital silence and simulated music. Duplicating
the right-current slice at the second check on a software copy
revoked the writer grant. Both channel energies stayed zero.
No fault was injected on hardware.

| Physical test with shared C check | ALSA Start (ms) | Early check (ms) | Ready (ms) | First nonzero write (ms) | VI / supply at ready |
| --- | ---: | ---: | ---: | ---: | ---: |
| Silence | 139 | 435 | 566 | — | 81 / 71 |
| Silence reopened | 88 | 383 | 509 | — | 80 / 70 |
| Quiet music | 136 | 432 | 559 | 608 | 80 / 70 |
| Quiet music reopened | 79 | 372 | 498 | 546 | 80 / 70 |

All times start at the WirePlumber request. The second check ran
at 63 or 64 VI packets and 54 supply packets. The first music
writes came 472 and 468 ms after ALSA Start, about 36 ms earlier
than the preceding pair on that clock. Setup before Start also
varied. This does not establish an application or acoustic latency.

Both music opens delivered every block (214 and 213). Both sides
matched one sample after prediction in all three windows per open
at 8 kHz. Correlations were 0.831–0.946. On reopen both channels
carried their previous thermal estimates forward and qualified again
in block 68. The oldest receipt at write completion was 6.20 ms.
The smallest estimated lead on the playback clock was 8.787 ms.
The reopened writer saw 481 pending frames twice during startup,
just above the 480-frame rejection boundary. No underrun occurred.
These short idle-system trials do not establish margin under load.

Both amps reported idle without errors within 19.5 ms of the drop
request in all four runs. Each restored all six controls and closed
the PCMs. The standalone feedback test passed under address and
undefined behavior sanitizers on the Mac and alongside the split
renderer test on ARM64. There was no installation or change to the
desktop EQ, amplifier gain or protection settings.

## Speaker feedback timing across sleep

**December 25, 2026.** After a 5 h 26 min suspend on a separate desktop
kernel, both 5 ms sensor streams accepted 3,106 blocks. The next supply
reply missed its deadline. The two host arrival spans exceeded the DSP
intervals by 9.94 and 10.01 ms. Clock synchronization had resumed
shortly beforehand. This timing is consistent with clock correction,
but the log lacks an independent raw clock measurement.

[Review 52](../patches/52-asoc-pz13-feedback-replies.patch) now times
submission, completion and timeout checks with raw elapsed time plus
the suspend offset. The [Linux timekeeping guide](https://docs.kernel.org/core-api/timekeeping.html)
describes why raw time excludes frequency adjustments. Adding the suspend
offset makes a pre-sleep reply expire across sleep. The drift and
freshness limits are unchanged. Review 56 follows the same clock.

The [host replay](../tests/test_feedback_replies.py) covers both 5 ms
and 20 ms periods, both sensor inputs, positive and negative clock
correction and an outstanding reply across five simulated hours asleep.
It passed with Clang. In a separate 5 ms replay, applying a correction
of one twelfth second per second for 25 arrivals tripped the original
guard despite regular data delivery. The revised clock accepted all
25 and rejected a stale reply after simulated sleep. These tests do
not establish the cause of the original hardware fault. The public
build series is unchanged.

A separate private build (`wake1`) combined the clock change with two
desktop fixes. The original driver generated a noise burst on every open
to start a pilot signal in the DSP. The new driver uses the start of
actual playback at the existing low ceiling. It still requires a settled
pilot on both speakers before raising the level. The original supervisor
polled at five-second intervals and imposed a 65 s wait on every restart.
The revised supervisor can reopen an idle transport after two missed
one-second checks. It keeps the EQ node connected to clients and waits
for the driver after a sensor fault or a fault with recent playback.

On December 25 the PZ13 woke after 115.56 s in s2idle with the charger
and keyboard attached. The protected graph reported ready 164 ms after
kernel suspend exit. This measures driver readiness, not acoustic latency.
The pre-sleep stream recorded 57,179 blocks from each sensor path and
passed the pilot check. After wake the listener reported no startup hiss
and heard both channel tones clearly. The stream stayed up for the full
90 s observation, including clock synchronization, with no service restart.
The largest sampled clock correction was about 2.5 ms.

The next sleep on the same boot lasted about 2 h 13 min 46 s in s2idle.
Both amplifiers were attached at resume. The protected graph was ready
160 ms after kernel suspend exit. The listener reported seamless playback
without hiss. The clock service detected a time jump and selected a source
about 15 s after resume. Three minutes after resume the same playback
stream was running with no service restart or reported feedback fault.
The original 5 h 26 min interval and recovery from a real guard stop
remain unverified on this build.

The second sleep was on battery. The closest usable UPower discharge
rates and times to empty imply 41.33 Wh about 14 s before suspend entry
and 40.55 Wh about 10 s after exit. The interval averaged 0.35 W including
transitions. Allowing for the awake samples gives an estimated 0.33 W
during sleep, about 0.57% per hour at the reported 58.12 Wh full capacity.
The APSS counter recorded 8,026.4 s for the last sleep, but AOSD, CXSD
and DDR D4 all showed zero entries on this boot. An earlier battery
test reached 92% D4 on a
different build. These observations do not identify the cause.

### Protected speaker stream and platform sleep

**December 25, 2026.** Closing the internal speaker stream restored deep
sleep on the same private `wake1` boot. Pausing media alone left the
hardware stream and both speaker sensor paths open. The ADSP's last
recorded sleep exit preceded both earlier lid sleeps.

With media paused on battery, closing only that adapter closed all three
paths. SoundWire runtime-suspended and the LPASS macro and digital codec
clock enable counts each fell from three to zero. ADSP sleep advanced
4.73 s over 6.05 s of awake observation, compared with zero over the
preceding 4.04 s. The desktop EQ sink stayed present and had no fallback
output. No test sound played and no microphone was opened.

| Hardware stream at suspend | Power | Time asleep | DDR D4 | Share |
|---|---|---:|---:|---:|
| Open | Charger | 115.56 s | 0 s | 0% |
| Open | Battery | 8,026.4 s | 0 s | 0% |
| Closed | Battery | 106.735 s | 98.858 s | 92.62% |
| Reopened | Battery | 109.489 s | 0 s | 0% |
| Open, idle suspend | Battery | 2,336.967 s | 0 s | 0% |
| Closed automatically | Battery | 112.369 s | 100.921 s | 89.81% |

With the stream closed, the difference between the
[Linux BOOTTIME and MONOTONIC clocks](https://docs.kernel.org/core-api/timekeeping.html)
increased by 106.735 s.
The journal's wall interval less its monotonic interval agreed within
1 ms. APSS counted one entry but its 71.6 ms record covered only the
transition. AOSD, CXSD and the separate DDR counter each agreed with D4
within 2 ms. D0 plus D4 accounted for the full 234.71 s sampling window
within 2 ms. ADSP recorded 207.93 s of sleep in that window. Even allowing
for all the awake time and 250 ms of timing margin, at least 79.70 s
overlapped system sleep.

After reopening, the protected graph reported ready 447 ms after kernel
suspend exit. Both clock counts returned to three. The ADSP recorded
zero sleep over a further 633 s awake. The same EQ sink, volume, mute,
amplifier settings and supervisor remained in place.

With the hardware stream reopened and media still paused, the next
battery lid sleep lasted 109.489 s by both the clocks and the journal.
ADSP, AOSD, CXSD, DDR and D4 counts and durations were unchanged.
D0 accounted for the entire 290.369 s observation within 1 ms. APSS
recorded 97.826 s. The 11.663 s difference remains unexplained. Neither
the sleep duration nor the D4 result relies on the APSS duration.
The driver logged the old sensor release 63 ms **after** kernel suspend
exit and checked the protected graph at 165 ms. No service restart,
guard fault or change to the EQ or amplifier settings was observed.

The next idle suspend lasted 2,336.967 s with the stream open. D4,
AOSD and CXSD again recorded no entries. The old sensors were released
57 ms after resume. Logging out then closed all three paths, so the
subsequent ADSP sample includes awake time with the stream closed.

The first manual release preceded lid close by 137 s. To test the
timing needed for normal use, the existing private speaker service
took a [logind sleep delay lock](https://systemd.io/INHIBITOR_LOCKS/).
It closed only the internal adapter at the sleep request and kept
the desktop EQ connected. The driver released both sensor streams
166 ms after lid close. SoundWire and the codec reported suspended
after a 3.91 s wait, before the desktop processes froze.

During this battery lid test, D4 advanced 100.921 s in 112.369 s asleep.
The three SoC counters agreed with D4 within 2 ms. The two samples
bracketing suspend spanned 118.921 s, of which the ADSP slept 117.770 s.
Even assigning all 6.552 s awake to ADSP sleep and allowing 250 ms for
timing uncertainty, at least 110.968 s of ADSP sleep overlapped host
sleep. APSS recorded just 21 ms. The Linux clocks and journal agreed
on the host interval within 1 ms.

The protected graph passed its checks 444 ms after kernel suspend exit.
Playback and both sensor paths reopened, with the same supervisor,
EQ output, volume, mute and amplifier settings. The user heard no hiss
and confirmed clear playback when resuming their own media. There
was no guard fault or service restart through clock resynchronization
and the check nine minutes after wake. The same tested command was
retained for the user without restarting audio.
All three paths close together, so these tests cannot distinguish which
one prevented deep sleep. First audible output latency and long-term
battery savings remain unmeasured.

The desktop also lost its speaker output across logout and sign-in.
The user manager stayed running. PipeWire restarted but the speaker
service remained stopped, leaving only a dummy sink. Starting the
original speaker unit restored the prior output and volume. A per-user
[systemd dependency](https://www.freedesktop.org/software/systemd/man/latest/systemd.unit.html)
now requests that same unit when PipeWire starts. Verifying PipeWire
alone queued one speaker start with this link and none without it.
A fresh login with the link in place remains untested.
