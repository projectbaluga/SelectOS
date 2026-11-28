#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REFERENCE="${SELECTOS_KERNEL_REFERENCE_DIR:-$ROOT/dist/native}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT

for file in vmlinuz kernel.config KERNEL-BUILD-INFO.txt KERNEL-SHA256SUMS; do
  [[ -s "$REFERENCE/$file" ]] || {
    echo "ERROR: Reference kernel output is missing: $REFERENCE/$file" >&2
    exit 1
  }
done

export SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-1767225600}"
export SELECTOS_KERNEL_CACHE_DIR="${SELECTOS_KERNEL_CACHE_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/selectos-kernel}"
export SELECTOS_KERNEL_WORK="$WORK/kernel-work"
export SELECTOS_NATIVE_OUT="$WORK/rebuild"
mkdir -p "$SELECTOS_KERNEL_WORK" "$SELECTOS_NATIVE_OUT"

echo "Rebuilding the pinned kernel in a fresh build directory..."
bash "$ROOT/scripts/build-native-kernel.sh"

for file in vmlinuz kernel.config KERNEL-BUILD-INFO.txt KERNEL-SHA256SUMS; do
  if ! cmp -s "$REFERENCE/$file" "$SELECTOS_NATIVE_OUT/$file"; then
    echo "ERROR: Independent kernel rebuild differs: $file" >&2
    if [[ "$file" == "KERNEL-BUILD-INFO.txt" ]]; then
      diff -u "$REFERENCE/$file" "$SELECTOS_NATIVE_OUT/$file" || true
    fi
    exit 1
  fi
done

echo "Independent Native kernel rebuild is byte-for-byte identical."
