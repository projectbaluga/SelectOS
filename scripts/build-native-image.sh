#!/usr/bin/env bash
set -Eeuo pipefail
if [[ "${SELECTOS_BUILD_NATIVE_EXPERIMENTAL:-0}" != "1" ]]; then
  echo "ERROR: This image is experimental. Set SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 to continue." >&2; exit 1
fi
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
DIST="${ROOT}/dist/native"
OUT="${SELECTOS_NATIVE_IMAGE_OUT:-${DIST}/SelectOS-native-experimental.img}"
TMP_OUT="${OUT}.tmp.${BASHPID}"
SIZE_MB="${SELECTOS_NATIVE_IMAGE_SIZE_MB:-512}"
MNT="" LOOP="" PART=""
SIGNED_STATUS=false
if [[ "${SELECTOS_USE_SIGNED_ARTIFACTS:-0}" == "1" ]]; then SIGNED_STATUS=true; fi
required=("${DIST}/EFI/BOOT/BOOTX64.EFI" "${DIST}/EFI/BOOT/grubx64.efi" "${DIST}/EFI/BOOT/mmx64.efi" "${DIST}/BOOTLOADER-BUILD-INFO.txt" "${ROOT}/EFI/BOOT/grub.cfg" "${ROOT}/config/grub-native.cfg" "${ROOT}/config/select.json" "${DIST}/vmlinuz" "${DIST}/select-native.img" "${DIST}/selectos.efi" "${DIST}/selectos-native.efi" "${DIST}/selectos-recovery.efi")
if [[ "${SELECTOS_USE_SIGNED_ARTIFACTS:-0}" == "1" ]]; then
  required+=("${DIST}/vmlinuz.signed" "${DIST}/selectos.efi.signed" "${DIST}/selectos-native.efi.signed" "${DIST}/selectos-recovery.efi.signed")
fi
for f in "${required[@]}"; do [[ -s "$f" ]] || { echo "ERROR: Required input missing or empty: $f" >&2; exit 1; }; done
for cmd in dd parted losetup mkfs.vfat mount umount sync file install sleep mv rm cp mkdir rmdir touch sha256sum; do
  command -v "$cmd" >/dev/null 2>&1 || { echo "ERROR: Missing build dependency: $cmd" >&2; exit 1; }
done
[[ "$SIZE_MB" =~ ^[0-9]+$ ]] && (( SIZE_MB >= 128 )) || { echo "ERROR: SELECTOS_NATIVE_IMAGE_SIZE_MB must be an integer >= 128." >&2; exit 1; }
(( EUID == 0 )) || { echo "ERROR: Run this image-packaging step as root (sudo)." >&2; exit 1; }
mkdir -p "$(dirname "$OUT")"
[[ ! -e "$OUT" ]] || { echo "ERROR: Refusing to overwrite existing image: $OUT" >&2; exit 1; }
cleanup() {
  set +e
  if [[ -n "$MNT" ]]; then umount "$MNT" 2>/dev/null || true; rmdir "$MNT" 2>/dev/null || true; fi
  if [[ -n "$LOOP" ]]; then losetup -d "$LOOP" 2>/dev/null || true; fi
  if [[ -n "$TMP_OUT" && -f "$TMP_OUT" ]]; then rm -f -- "$TMP_OUT"; fi
}
trap cleanup EXIT
echo "==> Building separate experimental native SelectOS image"
dd if=/dev/zero of="$TMP_OUT" bs=1M count="$SIZE_MB" status=none
parted -s "$TMP_OUT" mklabel gpt
parted -s "$TMP_OUT" mkpart ESP fat32 1MiB 100%
parted -s "$TMP_OUT" set 1 esp on
LOOP="$(losetup -fP --show "$TMP_OUT")"
PART="${LOOP}p1"
for attempt in {1..10}; do [[ -b "$PART" ]] && break; sleep 1; done
[[ -b "$PART" ]] || { echo "ERROR: Partition device did not appear: $PART" >&2; exit 1; }
mkfs.vfat -F 32 -n SELECTOS "$PART"
MNT="$(mktemp -d)"
mount "$PART" "$MNT"
mkdir -p "$MNT/EFI/BOOT" "$MNT/EFI/SelectOS" "$MNT/EFI/ubuntu" "$MNT/boot/grub" "$MNT/icons"
install -m 0644 "${DIST}/EFI/BOOT/BOOTX64.EFI" "$MNT/EFI/BOOT/BOOTX64.EFI"
install -m 0644 "${DIST}/EFI/BOOT/grubx64.efi" "$MNT/EFI/BOOT/grubx64.efi"
install -m 0644 "${DIST}/EFI/BOOT/mmx64.efi" "$MNT/EFI/BOOT/mmx64.efi"
install -m 0644 "${ROOT}/EFI/BOOT/grub.cfg" "$MNT/EFI/BOOT/grub.cfg"
install -m 0644 "${ROOT}/EFI/BOOT/grub.cfg" "$MNT/EFI/ubuntu/grub.cfg"
if [[ "${SELECTOS_USE_SIGNED_ARTIFACTS:-0}" == "1" ]]; then
  install -m 0644 "${DIST}/selectos.efi.signed" "$MNT/EFI/SelectOS/selectos.efi"
  install -m 0644 "${DIST}/selectos-native.efi.signed" "$MNT/EFI/SelectOS/selectos-native.efi"
  install -m 0644 "${DIST}/selectos-recovery.efi.signed" "$MNT/EFI/SelectOS/selectos-recovery.efi"
  install -m 0644 "${DIST}/vmlinuz.signed" "$MNT/boot/vmlinuz"
else
  install -m 0644 "${DIST}/selectos.efi" "$MNT/EFI/SelectOS/selectos.efi"
  install -m 0644 "${DIST}/selectos-native.efi" "$MNT/EFI/SelectOS/selectos-native.efi"
  install -m 0644 "${DIST}/selectos-recovery.efi" "$MNT/EFI/SelectOS/selectos-recovery.efi"
  install -m 0644 "${DIST}/vmlinuz" "$MNT/boot/vmlinuz"
fi
install -m 0644 "${DIST}/select-native.img" "$MNT/boot/select.img"
install -m 0644 "${ROOT}/config/grub-native.cfg" "$MNT/boot/grub/grub.cfg"
install -m 0644 "${ROOT}/config/select.json" "$MNT/selectos.json"
install -m 0644 "${ROOT}/config/select.json" "$MNT/EFI/SelectOS/select.json"
touch "$MNT/gate.marker"
if [[ -d "${ROOT}/icons" ]]; then cp -r "${ROOT}/icons/." "$MNT/icons/"; fi
cat > "$MNT/SELECTOS-BUILD-INFO.txt" <<INFO
PRODUCT=SelectOS
RUNTIME=native-initramfs-bringup
LOGIN_FREE=true
BOOT_SELECTOR=grub-menu-with-native-uki-recovery-and-uefi-loader
OS_DISCOVERY=uefi-simple-filesystem-allowlist
UEFI_CHAINLOADER=loadimage-startimage-experimental
UEFI_APP_SIGNED=$SIGNED_STATUS
KERNEL_SIGNED=$SIGNED_STATUS
UKI_SIGNED=$SIGNED_STATUS
BOOTLOADER_SIGNED=true
BOOTLOADER_SOURCE=distribution-signed-packages
BOOT_ARCHITECTURE=distribution-signed-shim-grub-uki-or-uefi-loader-menu
RECOVERY_MODE=signed-recovery-uki-selectos.recovery=1
KERNEL_VERSION=6.18.65
PRODUCTION_READY=false
WARNING=Experimental boot chain; firmware trust/enrollment and physical hardware compatibility are not validated.
INFO
sync
umount "$MNT"; rmdir "$MNT"; MNT=""
losetup -d "$LOOP"; LOOP=""
trap - EXIT
mv -- "$TMP_OUT" "$OUT"
[[ -s "$OUT" ]] || { echo "ERROR: Native image was not created." >&2; exit 1; }

# The image packager runs as root because it needs loop devices and mounts.
# Return the completed artifact and its directory to the invoking workspace
# user before the unprivileged QEMU test (and artifact uploader) accesses it.
BUILD_UID="${SUDO_UID:-$(stat -c '%u' "$ROOT")}"
BUILD_GID="${SUDO_GID:-$(stat -c '%g' "$ROOT")}"
chown "$BUILD_UID:$BUILD_GID" "$OUT" "$DIST"
chmod 0755 "$DIST"
chmod 0644 "$OUT"
cat > "${DIST}/IMAGE-BUILD-INFO.txt" <<INFO
PRODUCT=SelectOS
RUNTIME=native-initramfs-bringup
LOGIN_FREE=true
BOOT_SELECTOR=grub-native-uki-menu
OS_DISCOVERY=uefi-simple-filesystem-allowlist
UEFI_CHAINLOADER=loadimage-startimage-experimental
UEFI_APP_SIGNED=$SIGNED_STATUS
KERNEL_SIGNED=$SIGNED_STATUS
UKI_SIGNED=$SIGNED_STATUS
BOOTLOADER_SIGNED=true
BOOTLOADER_SOURCE=distribution-signed-packages
BOOT_ARCHITECTURE=distribution-signed-shim-grub-uki-or-uefi-loader-menu
RECOVERY_MODE=signed-recovery-uki-selectos.recovery=1
KERNEL_VERSION=6.18.65
PRODUCTION_READY=false
WARNING=Experimental boot chain; firmware trust, first-stage signatures, QEMU/OVMF and physical hardware compatibility are not validated.
INFO
OUT_FOR_SUM="$OUT"
case "$OUT" in "$ROOT"/*) OUT_FOR_SUM="${OUT#"$ROOT"/}" ;; esac
SUM_FILES=("$OUT_FOR_SUM" "dist/native/UKI-BUILD-INFO.txt" "dist/native/selectos-native.efi" "dist/native/selectos-recovery.efi" "dist/native/BOOTLOADER-BUILD-INFO.txt" "dist/native/EFI/BOOT/BOOTX64.EFI" "dist/native/EFI/BOOT/grubx64.efi" "dist/native/EFI/BOOT/mmx64.efi" "dist/native/vmlinuz" "dist/native/select-native.img" "dist/native/selectos.efi" "dist/native/IMAGE-BUILD-INFO.txt")
if [[ "$SIGNED_STATUS" == "true" ]]; then
  SUM_FILES+=("dist/native/vmlinuz.signed" "dist/native/selectos.efi.signed" "dist/native/selectos-native.efi.signed" "dist/native/selectos-recovery.efi.signed")
  [[ ! -s "$DIST/SECURE-BOOT-SIGNING-INFO.txt" ]] || SUM_FILES+=("dist/native/SECURE-BOOT-SIGNING-INFO.txt")
fi
(cd "$ROOT" && sha256sum "${SUM_FILES[@]}" > "dist/native/IMAGE-SHA256SUMS")
file "$DIST/selectos.efi"; file "$OUT"
echo "Experimental native image created: $OUT"
echo "WARNING: UEFI handoff is experimental and the image is not production-ready."
