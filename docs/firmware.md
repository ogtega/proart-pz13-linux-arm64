# Firmware and userspace

No firmware is bundled. The development installation used board-specific
Qualcomm firmware obtained separately, plus audio topology and wireless
regulatory data. Kernel changes alone do not supply those dependencies.

Important groups include:

- ADSP/CDSP images, DTB payloads, and service descriptions for this ASUS board.
- WCN7850 WLAN and Bluetooth firmware and the board-specific wireless data.
  The DTS requests the [PZ36 calibration variant](research.md#wi-fi-and-bluetooth).
  Check that the early `board-2.bin` actually contains the matching record.
  Association alone cannot distinguish fallback to generic data.
- Audio topology for the PZ13's Qualcomm audio stack.
- GPU/video firmware and any camera calibration/tuning required by your stack.

Some device-tree firmware paths use
`qcom/x1p42100/ASUSTeK/proart-pz13/`; inspect the source and your distribution's
firmware loader logs for the exact requested names. Do not substitute another
laptop's calibration data merely because it uses the same SoC. Obtain files
through their respective distributors and retain their notices. Raw OEM driver
packages, calibration dumps, and activation data do not belong in this repository.

Include firmware needed before the root filesystem is mounted in the generated
initramfs. The November 14 test initially missed Bluetooth's
`qca/hmtbtfw20.tlv` and board-specific `qca/hmtnv20.b112`; explicitly including
both fixed the early lookup failure. Verify the generated archive as well as
the files installed on the root filesystem.

Ubuntu Snap integration needs more than an enabled AppArmor configuration.
`CONFIG_SQUASHFS_XATTR=y` provides the file capabilities required by Snap's
launcher and is enabled in the public config. The pinned upstream kernel lacks
the AppArmor `.notify` interface used for interactive prompting; Ubuntu carries
an additional [notification implementation](https://git.launchpad.net/~ubuntu-kernel/ubuntu/+source/linux/+git/resolute/tree/security/apparmor/notify.c).
[Snap 2.77.1's feature detector](https://github.com/canonical/snapd/blob/2.77.1/sandbox/apparmor/apparmor.go)
also expects the legacy `network` feature name and reports partial support with
this kernel's versioned network features. These need compatible kernel/userspace
integration and confinement tests; disabling AppArmor or changing feature labels
does not establish a working security boundary.

The tested installation also had sensor services, a sensor proxy, audio UCM/
recovery integration, keyboard/tablet-mode helpers, and a Wi-Fi recovery service.
These are not a packaged distribution here. The CDSP startup helper in
[`userspace/`](../userspace/README.md) is one component, not a complete installer.

The selected sleep policy stopped the sensor stack and monitor-interface capture,
disabled WoWLAN before entry, and queued sensor/audio recovery after return.
The installed machine-specific hook is deliberately not exported as a universal
drop-in: it contains service, user-session and PCI-address assumptions. Port that
policy deliberately to your installation and record the actual WoW state during
tests. Turning off Wi-Fi wake trades magic-packet wake for physical wake sources.
