#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
INIT="$ROOT/src/native-initramfs/init"
BUILDER="$ROOT/scripts/build-native-initramfs.sh"
UKI_BUILDER="$ROOT/scripts/build-native-uki.sh"
GRUB="$ROOT/config/grub-native.cfg"

bash -n "$INIT"
bash -n "$BUILDER"
bash -n "$UKI_BUILDER"
grep -q 'selectos.recovery=1' "$INIT"
grep -q 'enter_recovery' "$INIT"
grep -q 'cttyhack' "$BUILDER"
grep -q 'setsid' "$BUILDER"
grep -q 'SelectOS — Native recovery console' "$GRUB"
grep -q 'selectos-recovery.efi' "$GRUB"
grep -q 'selectos.recovery=1' "$UKI_BUILDER"
grep -q 'Recovery console requested' "$INIT"
grep -q 'EFI scanner failed' "$INIT"
# Block devices such as QEMU's USB mass-storage disk can appear after PID 1.
# Keep the bounded rescan in place so EFI discovery does not race enumeration.
grep -q 'device_wait_limit=15' "$INIT"
grep -q 'has_physical_block_device' "$INIT"
grep -q 'bb mdev -s' "$INIT"
echo "Native recovery and device-enumeration regression checks passed."
