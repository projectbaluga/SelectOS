# Native SelectOS runtime — implementation status

## Current experimental scope

SelectOS Native has a source-controlled Linux PID 1/initramfs and a separate
pre-OS UEFI manager. It remains an experimental bring-up system, not a
production multi-boot release.

Implemented:
- Source-controlled PID 1 mounts proc, sysfs, devtmpfs, devpts and volatile
  tmpfs, populates devices with BusyBox mdev, and reports block devices.
- No username/password login, auth client, LAN, internet, PostgreSQL or
  Control Center dependency exists in the boot path.
- Linux kernel source is pinned to upstream Linux 6.18.65 by archive SHA-256;
  the x86_64 kernel config fragment is tracked in the repository.
- Kernel build metadata records source hash, config and compiler/binutils
  versions. Initramfs staging normalizes timestamps, uses sorted newc cpio,
  and deterministic gzip headers.
- GRUB is the Native image's first-stage menu and presents Native runtime,
  recovery console and the experimental UEFI OS-loader manager as separate
  choices.
- Recovery boot passes `selectos.recovery=1` to PID 1 and opens a local
  BusyBox shell on the firmware/GRUB console. Mount failures are logged;
  scanner failure requests recovery.
- The optional signing helper creates separately signed EFI-manager and
  kernel copies and verifies them against the supplied certificate.

## Important architecture boundaries

UEFI firmware services exist before the kernel takes control. The UEFI
manager runs in that stage and may use `LoadImage`/`StartImage`. Linux PID 1
runs later in the initramfs and cannot directly execute EFI applications.
The Native boot flow therefore uses GRUB as one first-stage menu with three
explicit paths; it does not mix UEFI Boot Services into PID 1.

The Native kernel and initramfs are now built independently of the opaque
compatibility image. The current build still extracts the shim/GRUB EFI
first-stage binaries from `gate-test.img.gz`; a separately pinned and
audited source for those binaries is still needed for a fully independent
build.

## Reproducibility boundary

The kernel source archive is version- and SHA-256-pinned, and its config is
tracked. Initramfs file ordering, ownership, timestamps and gzip headers are
normalized. Compiler, binutils, BusyBox, util-linux, cpio, gzip and host
package versions can still vary; they are recorded, but the build container
and every host package are not yet pinned to immutable digests. Therefore the
pipeline is more reproducible, but full bit-for-bit reproducibility has not
yet been claimed.

## Tests

Run host tests:

```sh
bash tests/test-native-efi-menu.sh
bash tests/test-native-recovery.sh
bash tests/test-uefi-loader.sh
bash tests/test-qemu-ovmf-handoff.sh
```

Run the builders with the dependencies documented in
[EXPERIMENTAL-NATIVE-IMAGE.md](EXPERIMENTAL-NATIVE-IMAGE.md). CI results must
be checked for the exact commit before claiming they pass.

## Not implemented / not validated

1. A complete independently sourced shim/GRUB bootloader chain.
2. Full recovery/rollback, filesystem repair, automatic fallback after all
   kernel/firmware failures, and production-grade diagnostics.
3. Full toolchain/container pinning for bit-for-bit reproducible builds.
4. Verified Secure Boot chain including first-stage loader trust and key
   enrollment on representative firmware.
5. Physical UEFI compatibility testing across vendors and storage controllers.
6. Production Windows/Linux loader handoff across supported hardware.

This code does not yet qualify as a complete production login-free
multi-boot release. Keep the known working boot path available and do not
flash or deploy this experimental image as a replacement.

## Safety rules

- Never overwrite the legacy `boot/select.img` or legacy compatibility image
  from the Native build.
- Never partition, format, repair, or write to disks during EFI discovery.
- Never execute discovered EFI files from Linux PID 1.
- Never write BootNext or efivarfs in this phase.
- Never require Control Center/server availability for initial boot.
- Never describe the Native milestone as production-ready.
