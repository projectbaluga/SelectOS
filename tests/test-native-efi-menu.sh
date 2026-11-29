#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MENU="$ROOT/src/native-initramfs/efi-menu"
bash -n "$MENU"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/sys/sda1" "$TMP/dev" "$TMP/bin" "$TMP/mount-root" "$TMP/console"
: > "$TMP/sys/sda1/partition"
: > "$TMP/dev/sda1"
printf 'MAJOR=8\nMINOR=1\nPARTN=1\nPARTTYPE={C12A7328-F81F-11D2-BA4B-00A0C93EC93B}\n' > "$TMP/sys/sda1/uevent"

cat > "$TMP/bin/blkid" <<'MOCK'
#!/bin/bash
field=""
low_level=0
while (($#)); do
  case "$1" in
    -p) low_level=1; shift ;;
    -s) field="$2"; shift 2 ;;
    *) shift ;;
  esac
done
case "$field" in
  PART_ENTRY_TYPE)
    if [[ "$low_level" == 1 ]]; then
      [[ "${SELECTOS_TEST_BLKID_FALLBACK:-0}" == 1 ]] || exit 2
      echo "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
    else
      exit 2
    fi
    ;;
  PARTUUID) echo "1111-2222" ;;
esac
MOCK
cat > "$TMP/bin/mount" <<'MOCK'
#!/bin/bash
case "$*" in
  *"ro,nosuid,nodev,noexec"*) : ;;
  *) echo "mount options were not read-only/noexec: $*" >&2; exit 1 ;;
esac
if [[ "${SELECTOS_TEST_MOUNT_FAIL:-0}" == 1 ]]; then
  echo "simulated FAT mount failure" >&2
  exit 1
fi
for last; do :; done
printf '%s\n' "$*" >> "$SELECTOS_TEST_MOUNT_LOG"
mkdir -p "$last/EFI/Microsoft/Boot"
: > "$last/EFI/Microsoft/Boot/bootmgfw.efi"
MOCK
cat > "$TMP/bin/umount" <<'MOCK'
#!/bin/sh
exit 0
MOCK
chmod +x "$TMP/bin/"*
printf '1\n' > "$TMP/console/input"

# Replace only BusyBox utility paths for a host-side fixture run.
mkdir -p "$TMP/bin/bin"
for cmd in rm tr wc sed; do
  ln -s "$(command -v "$cmd")" "$TMP/bin/bin/$cmd"
done
sed \
  -e "s|/bin/rm|$TMP/bin/bin/rm|g" \
  -e "s|/bin/tr|$TMP/bin/bin/tr|g" \
  -e "s|/bin/busybox wc|$TMP/bin/bin/wc|g" \
  -e "s|/bin/busybox tr|$TMP/bin/bin/tr|g" \
  -e "s|/bin/busybox sed|$TMP/bin/bin/sed|g" \
  "$MENU" > "$TMP/menu-test"
chmod +x "$TMP/menu-test"

run_menu() {
  SELECTOS_SYS_BLOCK="$TMP/sys" \
  SELECTOS_DEV_ROOT="$TMP/dev" \
  SELECTOS_MOUNT_ROOT="$TMP/mount-root" \
  SELECTOS_CONSOLE="$TMP/console/input" \
  SELECTOS_BLKID="$TMP/bin/blkid" \
  SELECTOS_MOUNT="$TMP/bin/mount" \
  SELECTOS_UMOUNT="$TMP/bin/umount" \
  SELECTOS_TEST_MOUNT_LOG="$TMP/mount.log" \
  SELECTOS_TEST_BLKID_FALLBACK="${SELECTOS_TEST_BLKID_FALLBACK:-0}" \
  SELECTOS_TEST_MOUNT_FAIL="${SELECTOS_TEST_MOUNT_FAIL:-0}" \
  bash "$TMP/menu-test"
}

# Primary path: consume the kernel's PARTTYPE field without relying on blkid.
if ! output="$(run_menu 2>"$TMP/stderr")"; then
  cat "$TMP/stderr" >&2
  echo "EFI menu returned a failure." >&2
  exit 1
fi
for expected in "Recognized EFI System Partition" Windows 'Napili:' 'Hindi pa available ang UEFI handoff'; do
  if ! grep -q "$expected" <<< "$output"; then
    echo "Missing expected primary-path output: $expected" >&2
    printf '%s\n' "$output" >&2
    exit 1
  fi
done
grep -q 'ro,nosuid,nodev,noexec' "$TMP/mount.log"

# Fallback path: remove PARTTYPE and require an explicit blkid -p probe.
rm -f "$TMP/sys/sda1/uevent"
: > "$TMP/mount.log"
if ! output="$(SELECTOS_TEST_BLKID_FALLBACK=1 run_menu 2>"$TMP/stderr")"; then
  cat "$TMP/stderr" >&2
  echo "EFI menu fallback probe returned a failure." >&2
  exit 1
fi
grep -q 'Recognized EFI System Partition' <<< "$output"
grep -q 'Windows' <<< "$output"

# Mount failures must be visible in serial diagnostics, not silently skipped.
if output="$(SELECTOS_TEST_BLKID_FALLBACK=1 SELECTOS_TEST_MOUNT_FAIL=1 run_menu 2>"$TMP/stderr")"; then
  :
else
  cat "$TMP/stderr" >&2
  echo "EFI menu mount-failure fixture returned a failure." >&2
  exit 1
fi
grep -q 'read-only FAT mount failed: simulated FAT mount failure' <<< "$output"

# No firmware-write or command-execution mechanism is permitted in this phase.
if grep -Eiq 'BootNext|efivarfs|(^|[[:space:]])(exec|chroot)[[:space:]]' "$MENU"; then
  echo "Unexpected firmware write or execution path in EFI menu." >&2
  exit 1
fi
echo "Native EFI menu sysfs PARTTYPE, blkid fallback, diagnostics, and read-only selection tests passed."
