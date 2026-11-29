# QEMU/OVMF Native Boot Validation

## Scope
These tests exercise selected experimental Native UEFI boot components in a virtual UEFI environment. They are useful for boot regression testing but do not establish product-level dual-boot installation, existing OS preservation, physical compatibility, or agentless runtime monitoring.

## Full Native GPT/ESP boot
tests/test-qemu-native-image-boot.sh boots the generated dist/native/SelectOS-native-experimental.img as a virtual USB mass-storage disk under OVMF. It checks the normal Native boot path and a recovery image path, including interaction with the recovery shell.

Run after building the image:

```sh
bash tests/test-qemu-native-image-boot.sh
```

## UEFI OS-loader manager handoff
tests/test-qemu-ovmf-handoff.sh isolates the experimental GNU-EFI manager. It uses a test EFI child application and checks generic LoadImage/StartImage handoff and return behavior.

Run with:

```sh
bash tests/test-qemu-ovmf-handoff.sh
```

A generic test child is not Windows Boot Manager or a real Linux distribution loader. Passing this test does not prove that an installed OS boots.

## Product-level tests still required
- Install SelectOS beside an existing Windows 11 installation on a disposable virtual disk and verify Windows remains intact.
- Test supported Linux and multi-OS layouts.
- Verify original EFI files and NVRAM entries are preserved and rollback works.
- Validate actual OS handoff, not just a synthetic EFI child.
- Prototype and validate SelectOS-managed agentless monitoring while the selected OS runs.
- Verify secure telemetry delivery to the Control Center and offline buffering.

QEMU/OVMF coverage is not a substitute for physical UEFI validation. See [PHYSICAL-UEFI-VALIDATION.md](PHYSICAL-UEFI-VALIDATION.md).
