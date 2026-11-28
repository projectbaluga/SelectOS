# QEMU/OVMF Native boot validation

CI runs two separate UEFI tests.

## Full Native GPT/ESP boot

`tests/test-qemu-native-image-boot.sh` boots the actual
`dist/native/SelectOS-native-experimental.img` as a USB mass-storage disk
under OVMF. The image contains a GPT EFI System Partition, distribution-
signed shim/GRUB/MokManager, and the normal/recovery UKIs.

The test:
- Boots the default normal UKI and waits for the Native PID 1 serial marker.
- Creates a disposable copy of the image, changes only its GRUB menu default
  to the recovery UKI, and boots that copy.
- Waits for the recovery marker and sends a command over the emulated serial
  console to prove the interactive recovery shell executes input.
- Stops each QEMU instance after its success condition and fails on timeout,
  kernel panic, or early QEMU exit.

This validates the full GPT/ESP image's boot mechanics in the tested OVMF
configuration. It is not a Secure Boot policy test: the default CI OVMF
configuration does not enroll the SelectOS signing certificate and does not
prove a target PC trusts it.

Run after building the image:

```sh
bash tests/test-qemu-native-image-boot.sh
```

## UEFI OS-loader manager handoff

`tests/test-qemu-ovmf-handoff.sh` isolates the experimental GNU-EFI manager.
It boots a test EFI child from a FAT32 removable-media fixture and checks the
child's filesystem marker. This test does not replace the full Native image
boot test and does not prove that Windows or a Linux distribution boots.

Run with:

```sh
bash tests/test-qemu-ovmf-handoff.sh
```

QEMU/OVMF coverage is not a substitute for physical UEFI tests across
firmware vendors, Secure Boot states, NVMe/SATA controllers and real OS
loader layouts. See [PHYSICAL-UEFI-VALIDATION.md](PHYSICAL-UEFI-VALIDATION.md).
