# QEMU/OVMF Native boot validation

CI runs the full Native image boot test, the manager handoff test, and the Native audit sender test. The sender test also has its own lightweight `Native UEFI audit tests` workflow so it does not wait for the kernel image build.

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

## Native UEFI audit sender

`tests/test-qemu-ovmf-audit.py` builds the GNU-EFI manager and a marker child,
then boots both under OVMF. The positive case receives a real guest-originated
HTTP POST and asserts the POST method, `/v1/native/audits` path,
`X-SelectOS-Audit-Token`, JSON content type/body limit, firmware and SMBIOS
inventory, and selected boot-entry label/path. Separate boots prove the child
still launches with no network device, an unreachable receiver, a receiver that
delays its response past the HTTP timeout, and malformed sender configuration.

Run with:

```sh
python3 tests/test-qemu-ovmf-audit.py
```

The test uses a disposable FAT32 image and does not modify persistent firmware
variables or host disks. The test-only child writes a marker to its disposable
FAT image to prove that the selected EFI application executed.

QEMU/OVMF coverage is not a substitute for physical UEFI tests across
firmware vendors, Secure Boot states, NVMe/SATA controllers and real OS
loader layouts. See [PHYSICAL-UEFI-VALIDATION.md](PHYSICAL-UEFI-VALIDATION.md).
