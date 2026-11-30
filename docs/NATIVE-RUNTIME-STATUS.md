# Native SelectOS runtime — implementation status

## Current experimental scope

SelectOS Native has a source-controlled Linux PID 1/initramfs and a separate
pre-OS UEFI manager and two systemd UKIs for normal and recovery boot. It remains an experimental bring-up system, not a
production multi-boot release.

Implemented:
- Native UEFI selector reads `\EFI\SelectOS\select.json` from its own ESP volume using bounded, read-only file access and a freestanding bounded JSON parser. Branding, loader rename/subtitle, ordering, hide rules, default selection and `show_all_entries` filtering are supported; missing/malformed configuration falls back to built-in labels.
- The native menu supports Up/Down, Enter, q/Esc, and digit-plus-Enter compatibility. The branded header and selection bar use named UEFI text palette constants.
- The SelectOS SVG mark is rasterized to embedded 24-bit BMP assets at 64px and 128px. The manager discovers GOP without changing display mode, fills a navy background, blits the mark and draws the menu; missing GOP or graphics errors use the text-mode fallback.

- Source-controlled PID 1 mounts proc, sysfs, devtmpfs, devpts and volatile
  tmpfs, populates devices with BusyBox mdev, and reports block devices.
- No username/password login, auth client, LAN, internet, PostgreSQL or
  Control Center dependency exists in the boot path.
- Linux kernel source is pinned to upstream Linux 6.18.65 by archive SHA-256;
  the x86_64 kernel config fragment is tracked in the repository.
- Kernel build metadata records source hash, config and compiler/binutils
  versions. Initramfs staging normalizes timestamps, uses sorted newc cpio,
  and deterministic gzip headers.
- The Native first stage is assembled from distribution-signed shim/GRUB/MokManager packages rather than the legacy image. GRUB presents a normal Native UKI, a separate recovery UKI, the experimental UEFI OS-loader manager, and a direct-kernel diagnostic fallback.
- Recovery boot passes `selectos.recovery=1` to PID 1 and opens a local
  BusyBox shell on the firmware/GRUB console. Mount failures are logged;
  scanner failure requests recovery.
- The optional signing helper signs the normal and recovery UKIs (covering kernel, initramfs and embedded command line), the experimental manager, and a diagnostic kernel copy; it verifies signatures against the supplied certificate.

## Important architecture boundaries

UEFI firmware services exist before the kernel takes control. The UEFI
manager runs in that stage and may use `LoadImage`/`StartImage`. Linux PID 1
runs later in the initramfs and cannot directly execute EFI applications.
The Native boot flow therefore uses GRUB as one first-stage menu with three
explicit paths; it does not mix UEFI Boot Services into PID 1.

The Native kernel, initramfs, UKIs and first-stage shim/GRUB/MokManager packages are staged independently of `gate-test.img.gz`. Package versions and hashes are recorded. The apt repository snapshot and package versions are not yet locked to an immutable dated mirror.

## Reproducibility boundary

The kernel source archive is version- and SHA-256-pinned, and its config is
tracked. Initramfs file ordering, ownership, timestamps and gzip headers are
normalized. Compiler, binutils, BusyBox, util-linux, cpio, gzip, systemd-ukify and host package versions can still vary; they are recorded, but the build runner and apt package snapshot are not pinned to immutable digests. CI rebuilds the initramfs twice from identical inputs and compares archive and metadata. Kernel identity/config timestamps are normalized, but an independent second kernel build is not yet compared. Full pipeline bit-for-bit reproducibility is therefore not claimed.

## Tests

Run host tests:

```sh
bash tests/test-native-efi-menu.sh
bash tests/test-native-recovery.sh
bash tests/test-uefi-loader.sh
bash tests/test-qemu-ovmf-handoff.sh
python3 tests/test-qemu-ovmf-audit.py
bash tests/test-qemu-native-image-boot.sh
sudo bash tests/test-native-reproducibility.sh
```

Run the builders with the dependencies documented in
[EXPERIMENTAL-NATIVE-IMAGE.md](EXPERIMENTAL-NATIVE-IMAGE.md). CI results must
be checked for the exact commit before claiming they pass.

## Not implemented / not validated

1. A dated immutable apt snapshot and package-version lock for shim/GRUB/MokManager and the build toolchain.
2. Full recovery/rollback, filesystem repair, automatic fallback after all
   kernel/firmware failures, and production-grade diagnostics.
3. Full immutable host toolchain/container pinning and a second independent kernel-build comparison.
4. Verified Secure Boot chain including MOK enrollment and Secure-Boot-enabled OVMF/physical firmware testing.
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
