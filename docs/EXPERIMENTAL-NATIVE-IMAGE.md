# Experimental native SelectOS image

This procedure builds a separate experimental x86_64 UEFI image. It does not
replace the legacy image or claim production readiness.

## Build dependencies

On Ubuntu 24.04:

```sh
sudo apt-get update
sudo apt-get install -y build-essential gcc g++ make binutils gnu-efi busybox-static cpio gzip coreutils file parted dosfstools util-linux bc bison flex libssl-dev libelf-dev libncurses-dev dwarves rsync curl xz-utils shim-signed grub-efi-amd64-signed grub-efi-amd64-bin systemd-ukify systemd-boot-efi
```

Build the Native artifacts:

```sh
SOURCE_DATE_EPOCH=1767225600 SELECTOS_KERNEL_JOBS=2 bash scripts/build-native-kernel.sh
bash scripts/prepare-native-bootloader.sh
bash scripts/build-uefi-loader.sh
sudo SOURCE_DATE_EPOCH=1767225600 bash tests/test-native-reproducibility.sh
bash scripts/build-native-uki.sh
sudo SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 bash scripts/build-native-image.sh
```

The Native outputs are kept under `dist/native/`:

- `vmlinuz`: Linux 6.18.65 built from the upstream source archive with a
  pinned SHA-256 and tracked x86_64 configuration.
- `select-native.img`: BusyBox PID 1/initramfs, built as sorted newc cpio
  with normalized timestamps and deterministic gzip headers.
- `selectos-native.efi` and `selectos-recovery.efi`: systemd UKIs, each
  embedding the kernel, initramfs and a fixed kernel command line.
- `selectos.efi`: experimental GNU-EFI OS-loader discovery/handoff manager.
- `EFI/BOOT/`: distribution-signed shim, GRUB and MokManager staged from
  installed Ubuntu packages.
- `SelectOS-native-experimental.img`: GPT disk image with a FAT32 EFI System
  Partition and the Native boot assets.

Kernel, initramfs, UKI and first-stage package versions/hashes are recorded in
separate build-info and checksum manifests. CI compares two consecutive
initramfs builds. The runner image and apt repository are not yet pinned to an
immutable snapshot; full pipeline bit-for-bit reproducibility is not claimed.

## Unified boot architecture

The Native image uses distribution-signed shim and GRUB as the first stage.
GRUB presents four entries:

1. **SelectOS Native runtime (UKI)** — chainloads the normal UKI. The UKI
   contains the Linux kernel, source-controlled initramfs and fixed console
   command line.
2. **SelectOS Native recovery console (UKI)** — chainloads a separate UKI
   whose embedded command line includes `selectos.recovery=1`.
3. **SelectOS UEFI OS loader menu (experimental)** — starts the separate
   UEFI application while firmware Boot Services still exist. It scans a
   fixed allowlist and uses `LoadImage`/`StartImage`.
4. **SelectOS Native runtime (GRUB diagnostic fallback)** — loads the
   separate kernel and initramfs directly for diagnostics. This split path is
   not the preferred Secure Boot path; use the signed UKI entries instead.

The UEFI manager and Linux PID 1 are separate execution stages. PID 1 runs
after firmware Boot Services have ended and cannot execute EFI applications.
Control Center, network access, PostgreSQL and authentication are not boot
dependencies.

The Native kernel, initramfs, UKIs and first-stage shim/GRUB/MokManager no
longer come from `gate-test.img.gz`. The legacy compatibility image continues
to use its historical extracted assets. Distribution package versions are
recorded, but not yet locked to a dated immutable apt snapshot.

## Recovery behavior

The recovery UKI embeds `selectos.recovery=1` and asks PID 1 to open a local
BusyBox shell on `/dev/console`. Critical procfs/sysfs mount failures and EFI
scanner failures request recovery. If no usable console exists, PID 1 remains
in a diagnostic loop. This is a basic recovery facility, not a full rollback,
filesystem repair or automatic fallback for every kernel/firmware failure.

## Secure Boot

The first stage uses distribution-signed shim/GRUB/MokManager packages. The
normal and recovery UKIs and the optional UEFI manager are unsigned by
default. An operator can create signed copies:

```sh
SELECTOS_SECURE_BOOT_KEY=/secure/offline/selectos.key \
SELECTOS_SECURE_BOOT_CERT=/secure/offline/selectos.crt \
  bash scripts/sign-native-efi.sh

sudo SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 \
SELECTOS_USE_SIGNED_ARTIFACTS=1 \
  bash scripts/build-native-image.sh
```

The UKI signature covers the kernel, initramfs and embedded command line
together. The signing helper verifies each output against the supplied
certificate. The operator must enroll that certificate in the machine's
supported trust database (typically shim MOK enrollment). SelectOS does not
disable Secure Boot, enroll keys, or modify firmware boot variables. The
complete chain still requires Secure-Boot-enabled OVMF and physical firmware
validation; see [SECURE-BOOT.md](SECURE-BOOT.md).

## Validation and release limits

CI performs shell/regression tests, builds the pinned kernel, compares two
initramfs outputs, creates both UKIs, verifies package/artifact checksums,
boots the full GPT/ESP image in OVMF for normal and recovery paths, probes the
interactive recovery shell, and runs the separate UEFI manager handoff test.

QEMU does not prove compatibility with every PC firmware, storage controller
or installed OS. Physical UEFI tests remain required; use
[PHYSICAL-UEFI-VALIDATION.md](PHYSICAL-UEFI-VALIDATION.md).

The manifest intentionally retains `PRODUCTION_READY=false`. Keep a known
working boot path and do not replace a production bootloader with this
experimental image.
