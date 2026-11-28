#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$ROOT/dist/native"
EPOCH="${SOURCE_DATE_EPOCH:-1767225600}"
[[ $EUID -eq 0 ]] || { echo "Run this check as root (sudo)." >&2; exit 1; }
SOURCE_DATE_EPOCH="$EPOCH" bash "$ROOT/scripts/build-native-initramfs.sh"
cp "$OUT/select-native.img" "$OUT/select-native.first.img"
cp "$OUT/BUILD-INFO.txt" "$OUT/BUILD-INFO.first.txt"
SOURCE_DATE_EPOCH="$EPOCH" bash "$ROOT/scripts/build-native-initramfs.sh"
cmp -s "$OUT/select-native.first.img" "$OUT/select-native.img" || {
  echo "ERROR: two initramfs builds from identical inputs differ." >&2
  sha256sum "$OUT/select-native.first.img" "$OUT/select-native.img" >&2
  exit 1
}
cmp -s "$OUT/BUILD-INFO.first.txt" "$OUT/BUILD-INFO.txt" || {
  echo "ERROR: initramfs build metadata changed between identical builds." >&2
  diff -u "$OUT/BUILD-INFO.first.txt" "$OUT/BUILD-INFO.txt" >&2 || true
  exit 1
}
rm -f "$OUT/select-native.first.img" "$OUT/BUILD-INFO.first.txt"
echo "Native initramfs reproducibility check passed for two consecutive builds."
