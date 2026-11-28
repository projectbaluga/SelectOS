#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/dist/native/EFI/BOOT"
for cmd in dpkg-query find install file sha256sum sbverify; do
  command -v "$cmd" >/dev/null 2>&1 || { echo "ERROR: missing command: $cmd" >&2; exit 1; }
done
packages=(shim-signed grub-efi-amd64-signed grub-efi-amd64-bin)
for package in "${packages[@]}"; do
  dpkg-query -W -f='${Status}\n' "$package" 2>/dev/null | grep -qx 'install ok installed' || {
    echo "ERROR: required signed bootloader package is not installed: $package" >&2
    exit 1
  }
done
find_first() {
  local pattern="$1" found
  found="$(find /usr/lib /usr/share -name "$pattern" -print -quit 2>/dev/null || true)"
  [[ -n "$found" && -s "$found" ]] || { echo "ERROR: cannot locate packaged bootloader file: $pattern" >&2; exit 1; }
  printf '%s\n' "$found"
}
SHIM="$(find_first 'shimx64.efi.signed.latest')"
GRUB="$(find_first 'grubx64.efi.signed')"
MOK="$(find_first 'mmx64.efi')"
mkdir -p "$OUT"
install -m 0644 "$SHIM" "$OUT/BOOTX64.EFI"
install -m 0644 "$GRUB" "$OUT/grubx64.efi"
install -m 0644 "$MOK" "$OUT/mmx64.efi"
for f in "$OUT/BOOTX64.EFI" "$OUT/grubx64.efi" "$OUT/mmx64.efi"; do
  file "$f" | grep -q 'PE32+.*EFI.*application.*x86-64' || {
    echo "ERROR: packaged bootloader is not an x86_64 EFI application: $f" >&2
    file "$f" >&2
    exit 1
  }
  sbverify --list "$f" >/dev/null || { echo "ERROR: EFI binary lacks a valid Authenticode signature: $f" >&2; exit 1; }
done
{
  echo 'BOOTLOADER_SOURCE=distribution-signed-packages'
  for package in "${packages[@]}"; do
    printf '%s=' "$package"
    dpkg-query -W -f='${Version}\n' "$package"
  done
  printf 'SHIM_SOURCE=%s\nGRUB_SOURCE=%s\nMOKMANAGER_SOURCE=%s\n' "$SHIM" "$GRUB" "$MOK"
  echo 'SHIM_SIGNATURE_PRESENT=true'
  echo 'GRUB_SIGNATURE_PRESENT=true'
  echo 'MOKMANAGER_SIGNATURE_PRESENT=true'
} > "$ROOT/dist/native/BOOTLOADER-BUILD-INFO.txt"
(
  cd "$ROOT"
  sha256sum dist/native/EFI/BOOT/BOOTX64.EFI dist/native/EFI/BOOT/grubx64.efi dist/native/EFI/BOOT/mmx64.efi dist/native/BOOTLOADER-BUILD-INFO.txt > dist/native/BOOTLOADER-SHA256SUMS
)
echo "Prepared distro-signed shim, GRUB and MokManager under $OUT"
