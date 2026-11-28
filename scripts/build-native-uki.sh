#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${SELECTOS_NATIVE_OUT:-$ROOT/dist/native}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
for cmd in ukify find file install; do
  command -v "$cmd" >/dev/null 2>&1 || { echo "ERROR: missing UKI build tool: $cmd" >&2; exit 1; }
done
[[ -s "$OUT/vmlinuz" && -s "$OUT/select-native.img" ]] || {
  echo "ERROR: build Native kernel and initramfs before creating UKIs." >&2
  exit 1
}
STUB="${SELECTOS_SYSTEMD_STUB:-}"
if [[ -z "$STUB" ]]; then
  STUB="$(find /usr/lib/systemd/boot/efi -maxdepth 1 -type f -name linuxx64.efi.stub -print -quit 2>/dev/null || true)"
fi
[[ -s "$STUB" ]] || { echo "ERROR: linuxx64.efi.stub not found; install systemd-boot-efi." >&2; exit 1; }
cat > "$WORK/os-release" <<'OSREL'
NAME="SelectOS"
ID=selectos
PRETTY_NAME="SelectOS Native Experimental"
VERSION_ID="0.1"
OSREL
CMDLINE="console=tty0 console=ttyS0,115200n8 rdinit=/init loglevel=7"
ukify build --stub="$STUB" --linux="$OUT/vmlinuz" --initrd="$OUT/select-native.img" \
  --cmdline="$CMDLINE" --os-release="@$WORK/os-release" --output="$OUT/selectos-native.efi"
ukify build --stub="$STUB" --linux="$OUT/vmlinuz" --initrd="$OUT/select-native.img" \
  --cmdline="$CMDLINE selectos.recovery=1" --os-release="@$WORK/os-release" --output="$OUT/selectos-recovery.efi"
for image in "$OUT/selectos-native.efi" "$OUT/selectos-recovery.efi"; do
  [[ -s "$image" ]] || { echo "ERROR: UKI output missing: $image" >&2; exit 1; }
  file "$image" | grep -q 'PE32+.*EFI.*application.*x86-64' || {
    echo "ERROR: UKI is not an x86_64 EFI application: $image" >&2
    file "$image" >&2
    exit 1
  }
done
UKIFY_VERSION="$(ukify --version 2>&1 | head -n 1)"
STUB_SHA256="$(sha256sum "$STUB" | awk '{print $1}')"
cat > "$OUT/UKI-BUILD-INFO.txt" <<INFO
UKI_TOOL_VERSION=$UKIFY_VERSION
SYSTEMD_STUB_PATH=$STUB
SYSTEMD_STUB_SHA256=$STUB_SHA256
KERNEL=vmlinuz
INITRD=select-native.img
NORMAL_UKI=selectos-native.efi
RECOVERY_UKI=selectos-recovery.efi
CMDLINE=console=tty0 console=ttyS0,115200n8 rdinit=/init loglevel=7
RECOVERY_CMDLINE_SUFFIX=selectos.recovery=1
SECURE_BOOT_SIGNED=false
INFO
(
  cd "$OUT"
  sha256sum selectos-native.efi selectos-recovery.efi UKI-BUILD-INFO.txt > UKI-SHA256SUMS
)
echo "Built separate Native and recovery Unified Kernel Images."
