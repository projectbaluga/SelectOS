# Experimental SelectOS Native Image

## Purpose and status
This guide describes how to build the repository's experimental x86_64 UEFI Native image. The image is a development foundation for the SelectOS startup environment. It is **not an installer for an existing Windows/Linux PC**, is not a production release, and does not implement the complete SelectOS management platform.

See [Product Vision](PRODUCT-VISION.md) and [Target Architecture](ARCHITECTURE.md) for the product target.

## Build dependencies
On Ubuntu 24.04, install the dependencies used by the current scripts:

```sh
sudo apt-get update
sudo apt-get install -y build-essential gcc g++ make binutils gnu-efi busybox-static cpio gzip coreutils file parted dosfstools util-linux bc bison flex libssl-dev libelf-dev libncurses-dev dwarves rsync curl xz-utils shim-signed grub-efi-amd64-signed grub-efi-amd64-bin systemd-ukify systemd-boot-efi
```

Build the current experimental artifacts:

```sh
SOURCE_DATE_EPOCH=1767225600 SELECTOS_KERNEL_JOBS=2 bash scripts/build-native-kernel.sh
bash scripts/prepare-native-bootloader.sh
bash scripts/build-uefi-loader.sh
sudo SOURCE_DATE_EPOCH=1767225600 bash tests/test-native-reproducibility.sh
bash scripts/build-native-uki.sh
sudo SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 bash scripts/build-native-image.sh
```

## Current outputs
The scripts stage artifacts under dist/native/, including:
- vmlinuz: pinned Linux kernel build.
- select-native.img: BusyBox PID 1/initramfs.
- selectos-native.efi and selectos-recovery.efi: normal and recovery UKIs.
- selectos.efi: experimental GNU-EFI loader manager.
- EFI/BOOT/: distribution-signed shim, GRUB, and MokManager package files.
- SelectOS-native-experimental.img: GPT/FAT32 development disk image.

The image builder creates a separate disk image. It does not inspect an existing Windows installation and does not perform a safe dual-boot installation. Do not use it as an installer or target a user's existing system disk.

## What current tests establish
QEMU/OVMF tests cover selected Native image boot mechanics and a generic EFI child-application handoff. They do not prove safe installation beside Windows 11 or another OS, preservation of an existing EFI System Partition/NVRAM configuration, complete OS discovery, production Windows/Linux boot, SelectOS remaining active after OS handoff, agentless runtime monitoring, or Control Center reporting.

## Secure Boot
The current build can stage distribution-signed first-stage packages and optionally sign selected artifacts using the repository helper. Signature verification by a build tool does not prove that a target PC trusts the certificate. Secure Boot policy, MOK enrollment, and physical firmware behavior require separate validation. Never silently disable Secure Boot or enroll keys.

## Product gaps
Before this image can become part of a product installer, the project needs a non-destructive installation/rollback workflow, supported OS discovery and handoff matrix, and a proven SelectOS-controlled agentless runtime monitoring architecture. See [NATIVE-RUNTIME-STATUS.md](NATIVE-RUNTIME-STATUS.md).
