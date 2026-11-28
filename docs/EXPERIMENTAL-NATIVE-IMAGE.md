# Experimental native SelectOS image

This procedure builds a separate experimental x86_64 UEFI image. It does not
replace the legacy image or claim production readiness.

## Build dependencies

On Debian/Ubuntu:

```sh
sudo apt-get update
sudo apt-get install -y build-essential gcc g++ make binutils gnu-efi busybox-static cpio gzip coreutils file parted dosfstools util-linux bc bison flex libssl-dev libelf-dev libncurses-dev dwarves rsync curl xz-utils shim-signed grub-efi-amd64-signed grub-efi-amd64-bin systemd-ukify systemd-boot-efi
```

Build the pinned Linux kernel, UEFI manager, and deterministic initramfs:

```sh
SOURCE_DATE_EPOCH=1767225600 SELECTOS_KERNEL_JOBS=2 bash scripts/build-native-kernel.sh
bash scripts/prepare-native-bootloader.sh
bash scripts/build-uefi-loader.sh
sudo SOURCE_DATE_EPOCH=1767225600 bash scripts/build-native-initramfs.sh
bash scripts/build-native-uki.sh
sudo SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 bash scripts/build-native-image.sh
```

The native outputs are kept under `dist/native/`:
- `vmlinuz`: Linux 6.18.65 built from the upstream source archive with a
  pinned SHA-256 and the tracked x86_64 config fragment.
- `select-native.img`: BusyBox PID 1/initramfs, built as sorted newc cpio
  with normalized timestamps and deterministic gzip headers.
- `selectos.efi`: GNU-EFI OS-loader discovery and handoff manager.
- `selectos-native.efi` and `selectos-recovery.efi`: systemd UKIs, each embedding the kernel, initramfs and fixed command line.
- `EFI/BOOT/`: distribution-signed shim, GRUB and MokManager staged from installed packages.
- `SelectOS-native-experimental.img`: separate GPT/FAT32 ESP image.

The kernel build records source digest, config and build tool versions in
`KERNEL-BUILD-INFO.txt`. The initramfs records its tool versions and
`SOURCE_DATE_EPOCH`. Bit-for-bit reproducibility still requires the same
compiler, binutils, BusyBox, util-linux, cpio, gzip and host environment; those
toolchain packages are recorded but not yet container-image pinned.

## Unified boot architecture

GRUB is the single first-stage menu for the Native image. Its menu offers:
1. **SelectOS Native runtime** — GRUB loads the independently built Linux
   kernel and the source-controlled initramfs; PID 1 starts offline.
2. **SelectOS Native recovery console** — the same kernel/initramfs starts
   with `selectos.recovery=1`, opening a local BusyBox recovery shell.
3. **UEFI OS loader menu (experimental)** — GRUB starts the separate UEFI
   application while UEFI services are still available; that application
   scans its fixed loader allowlist and uses `LoadImage`/`StartImage`.

The UEFI application and Linux PID 1 are separate execution stages by design:
PID 1 runs after firmware Boot Services are gone and must not try to execute
EFI applications itself. Control Center, network access, PostgreSQL and
authentication services are not part of the boot path.

The native kernel and initramfs no longer come from `gate-test.img.gz`.
However, the current image workflow still sources the first-stage
`BOOTX64.EFI`, `grubx64.efi` and `mmx64.efi` from the compatibility image.
Replacing those with separately pinned and audited bootloader packages is
still required before the entire image build is independent of that source.

## Recovery behavior

The recovery UKI embeds `selectos.recovery=1` and asks PID 1 to open a local shell on `/dev/console`.
Mount failures are logged and do not silently stop PID 1; an EFI scanner
failure opens the recovery console. If no usable console exists, PID 1 remains
in a safe diagnostic loop. This is a basic recovery facility, not yet a full
rollback, filesystem repair, or automatic boot-failure recovery system.

## UEFI-stage boot manager (experimental)

The application enumerates UEFI Simple File System volumes, opens only a
fixed allowlist of common loader paths read-only, and presents a firmware
keyboard menu. On selection it creates a file device path and calls UEFI
`LoadImage` and `StartImage` to hand control to the selected loader. It does
not pass input to a shell, construct arbitrary paths, change
`BootOrder`/`BootNext`, write NVRAM variables, or call `ExitBootServices`.
If a child loader returns, the menu is shown again.

It scans UEFI-readable filesystems rather than proving each volume is a GPT
EFI System Partition. Only the allowlisted paths in
`src/uefi/boot-manager.c` are recognized. Other architectures, vendor
layouts, and all Linux distributions are not covered.

## Secure Boot

The normal and recovery UKIs, plus the experimental UEFI manager, are unsigned by default. An operator may create separately signed copies using the optional helper:

```sh
SELECTOS_SECURE_BOOT_KEY=/secure/offline/selectos.key \
SELECTOS_SECURE_BOOT_CERT=/secure/offline/selectos.crt \
  bash scripts/sign-native-efi.sh
sudo SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 \
SELECTOS_USE_SIGNED_ARTIFACTS=1 \
  bash scripts/build-native-image.sh
```

Private keys must remain outside the repository and build artifacts. The first stage is sourced from distribution-signed shim/GRUB/MokManager packages. The UKI signature covers the kernel, initramfs and embedded command line together. The operator must enroll the signing certificate in the machine's supported trust database (typically MOK when using shim). The complete firmware → shim → GRUB → UKI trust chain, key enrollment and Secure Boot boot must still be verified on target firmware. See
[SECURE-BOOT.md](SECURE-BOOT.md).

## Validation and release limits

CI compiles the EFI application and pinned kernel, builds and compares two initramfs outputs, builds normal/recovery UKIs, packages distribution-signed first-stage assets, checks manifests, and runs both the EFI-manager handoff test and full Native GPT/ESP normal/recovery QEMU boots. A successful build does
not prove Windows/Linux boot handoff on every device. Physical UEFI testing
remains required; use [PHYSICAL-UEFI-VALIDATION.md](PHYSICAL-UEFI-VALIDATION.md).

The manifest intentionally retains `PRODUCTION_READY=false`. Keep a known
working boot path and do not replace a production bootloader with this
experimental image.
