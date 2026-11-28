#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
INIT="$ROOT/src/native-initramfs/init"
BUILDER="$ROOT/scripts/build-native-initramfs.sh"
GRUB="$ROOT/config/grub-native.cfg"

bash -n "$INIT"
bash -n "$BUILDER"
grep -q 'selectos.recovery=1' "$INIT"
grep -q 'enter_recovery' "$INIT"
grep -q 'cttyhack' "$BUILDER"
grep -q 'setsid' "$BUILDER"
grep -q 'SelectOS — Native recovery console' "$GRUB"
grep -q 'rdinit=/init selectos.recovery=1' "$GRUB"
grep -q 'selectos.recovery=1' "$GRUB"
grep -q 'Recovery console requested' "$INIT"
grep -q 'EFI scanner failed' "$INIT"
echo "Native recovery boot regression checks passed."
