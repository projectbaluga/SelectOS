#!/usr/bin/env bash
set -Eeuo pipefail
umask 022
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC="$ROOT/src/native-initramfs"
OUT="$ROOT/dist/native"
WORK="$(mktemp -d)"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-1767225600}"
trap 'rm -rf "$WORK"' EXIT
for cmd in busybox cpio gzip sha256sum file find sort install grep mknod blkid ldd awk touch head; do
  command -v "$cmd" >/dev/null 2>&1 || {
    echo "ERROR: Missing build dependency: $cmd" >&2
    echo "Debian/Ubuntu: sudo apt-get install busybox-static cpio gzip coreutils file" >&2
    exit 1
  }
done
(( EUID == 0 )) || { echo "ERROR: Run as root so the initramfs can contain /dev/console and /dev/null." >&2; exit 1; }
[[ -s "$SRC/init" && -s "$SRC/efi-menu" ]] || { echo "ERROR: native /init or EFI menu source is missing." >&2; exit 1; }
[[ "$SOURCE_DATE_EPOCH" =~ ^[0-9]+$ ]] || { echo "ERROR: SOURCE_DATE_EPOCH must be an integer." >&2; exit 1; }
BUSYBOX="$(command -v busybox)"
if ! file "$BUSYBOX" 2>/dev/null | grep -q 'statically linked'; then
  echo "ERROR: BusyBox must be statically linked (install busybox-static)." >&2
  exit 1
fi
mkdir -p "$WORK/root/bin" "$WORK/root/sbin" "$WORK/root/dev" "$WORK/root/proc" "$WORK/root/sys" "$WORK/root/run" "$WORK/root/tmp" "$WORK/root/mnt" "$OUT"
mknod -m 0600 "$WORK/root/dev/console" c 5 1
mknod -m 0666 "$WORK/root/dev/null" c 1 3
mknod -m 0666 "$WORK/root/dev/tty" c 5 0
install -m 0755 "$BUSYBOX" "$WORK/root/bin/busybox"
for applet in sh mount umount mkdir rmdir mdev clear cat sleep basename tr wc sed rm setsid cttyhack; do
  "$WORK/root/bin/busybox" --list | grep -qx "$applet" || {
    echo "ERROR: BusyBox is missing required applet: $applet" >&2
    exit 1
  }
  ln -s busybox "$WORK/root/bin/$applet"
done
BLKID_BIN="$(command -v blkid)"
ldd "$BLKID_BIN" > "$WORK/blkid.ldd"
if grep -q "not found" "$WORK/blkid.ldd"; then
  echo "ERROR: blkid has unresolved shared-library dependencies." >&2
  cat "$WORK/blkid.ldd" >&2
  exit 1
fi
# Bundle the real util-linux blkid and its exact runtime libraries. BusyBox
# does not ship the blkid applet in the Ubuntu static build used by CI.
while IFS= read -r library; do
  [[ -n "$library" && -f "$library" ]] || continue
  install -D -m 0755 "$library" "$WORK/root$library"
done < <(awk '{ for (i = 1; i <= NF; i++) if (substr($i, 1, 1) == "/") { print $i; break } }' "$WORK/blkid.ldd")
install -m 0755 "$BLKID_BIN" "$WORK/root/sbin/blkid"
install -m 0755 "$SRC/init" "$WORK/root/init"
install -m 0755 "$SRC/efi-menu" "$WORK/root/sbin/selectos-efi-menu"
# Normalize staged mtimes and archive ordering so identical inputs produce
# identical newc/gzip bytes (assuming the same pinned host toolchain).
find "$WORK/root" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
(
  cd "$WORK/root"
  LC_ALL=C find . -print0 | LC_ALL=C sort -z | \
    cpio --reproducible --null -o --format=newc --owner=0:0 2>"$WORK/cpio.log" | \
    gzip -n -9 > "$OUT/select-native.img"
)
BUSYBOX_VERSION="$("$BUSYBOX" 2>&1 | head -n 1)"
BLKID_VERSION="$("$BLKID_BIN" --version 2>&1 | head -n 1)"
CPIO_VERSION="$(cpio --version 2>&1 | head -n 1)"
GZIP_VERSION="$(gzip --version 2>&1 | head -n 1)"
cat > "$OUT/BUILD-INFO.txt" <<INFO
PRODUCT=SelectOS
RUNTIME=native-initramfs-bringup
LOGIN_FREE=true
OS_DISCOVERY=read-only-efi-esp-scan
BOOT_SELECTOR=keyboard-menu-selection-record-only
UEFI_CHAINLOADER=not-implemented
PRODUCTION_READY=false
WARNING=Experimental diagnostic initramfs; menu does not execute EFI loaders or change firmware boot settings.
SOURCE_DATE_EPOCH=$SOURCE_DATE_EPOCH
BUSYBOX_VERSION=$BUSYBOX_VERSION
BLKID_VERSION=$BLKID_VERSION
CPIO_VERSION=$CPIO_VERSION
GZIP_VERSION=$GZIP_VERSION
INFO
(
  cd "$OUT"
  sha256sum select-native.img BUILD-INFO.txt > SHA256SUMS
)
echo "Native initramfs archive built (kernel image is supplied separately by the image build):"
ls -lh "$OUT/select-native.img" "$OUT/BUILD-INFO.txt"
echo "NOT a complete bootable SelectOS release. See docs/NATIVE-RUNTIME-STATUS.md."
