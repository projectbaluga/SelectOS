#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${SELECTOS_NATIVE_OUT:-$ROOT/dist/native}"
WORK="${SELECTOS_KERNEL_WORK:-$(mktemp -d)}"
KEEP_WORK="${SELECTOS_KEEP_KERNEL_WORK:-0}"
VERSION="6.18.65"
ARCHIVE="linux-${VERSION}.tar.xz"
URL="https://cdn.kernel.org/pub/linux/kernel/v6.x/${ARCHIVE}"
SHA256="c92606f956f09dc50b5a0e2af9e86763fce27ada1647de97f8d1ac8cfc95801d"
SOURCE_DATE_EPOCH="${SOURCE_DATE_EPOCH:-1767225600}"
JOBS="${SELECTOS_KERNEL_JOBS:-2}"
SOURCE="$WORK/linux-${VERSION}"
BUILD="$WORK/build"
CACHE_DIR="${SELECTOS_KERNEL_CACHE_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/selectos-kernel}"
CACHE="$CACHE_DIR/${ARCHIVE}"

cleanup() {
  if [[ "$KEEP_WORK" != "1" && -z "${SELECTOS_KERNEL_WORK:-}" ]]; then
    rm -rf -- "$WORK"
  fi
}
if [[ -z "${SELECTOS_KERNEL_WORK:-}" ]]; then mkdir -p "$WORK"; fi
trap cleanup EXIT

for cmd in curl sha256sum tar xz make gcc ld bc bison flex perl python3 rsync head date install cp dpkg-query; do
  command -v "$cmd" >/dev/null 2>&1 || {
    echo "ERROR: Missing kernel build dependency: $cmd" >&2
    echo "Debian/Ubuntu: build-essential bc bison flex libssl-dev libelf-dev libncurses-dev dwarves rsync curl xz-utils" >&2
    exit 1
  }
done
[[ -s "$ROOT/config/kernel-x86_64.fragment" ]] || { echo "ERROR: Kernel config fragment missing." >&2; exit 1; }
[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || { echo "ERROR: SELECTOS_KERNEL_JOBS must be a positive integer." >&2; exit 1; }
[[ "$SOURCE_DATE_EPOCH" =~ ^[0-9]+$ ]] || { echo "ERROR: SOURCE_DATE_EPOCH must be an integer." >&2; exit 1; }
mkdir -p "$OUT" "$WORK" "$CACHE_DIR"

if [[ ! -s "$CACHE" ]]; then
  curl --fail --location --retry 3 --retry-delay 2 "$URL" -o "$CACHE"
fi
printf '%s  %s\n' "$SHA256" "$CACHE" | sha256sum --check --status || {
  echo "ERROR: Linux source archive SHA-256 mismatch." >&2
  exit 1
}

rm -rf -- "$SOURCE" "$BUILD"
mkdir -p "$SOURCE" "$BUILD"
tar -xJf "$CACHE" --strip-components=1 -C "$SOURCE"
export ARCH=x86_64
export KBUILD_BUILD_USER=selectos
export KBUILD_BUILD_HOST=reproducible
export KBUILD_BUILD_VERSION=1
export KBUILD_BUILD_TIMESTAMP="$(date -u -d "@$SOURCE_DATE_EPOCH" '+%a %b %e %H:%M:%S UTC %Y')"
export SOURCE_DATE_EPOCH
export KCONFIG_NOTIMESTAMP=1
export LOCALVERSION="-selectos"
export KBUILD_BUILD_SUFFIX=""

make -C "$SOURCE" O="$BUILD" x86_64_defconfig
"$SOURCE/scripts/kconfig/merge_config.sh" -m -O "$BUILD" "$BUILD/.config" "$ROOT/config/kernel-x86_64.fragment"
make -C "$SOURCE" O="$BUILD" olddefconfig

for option in CONFIG_EFI_STUB CONFIG_BLK_DEV_INITRD CONFIG_DEVTMPFS CONFIG_DEVTMPFS_MOUNT CONFIG_PROC_FS CONFIG_SYSFS CONFIG_TMPFS CONFIG_EFI_PARTITION CONFIG_VFAT_FS CONFIG_BLK_DEV_NVME CONFIG_SATA_AHCI CONFIG_FB_EFI CONFIG_USB_XHCI_HCD CONFIG_USB_HID CONFIG_SERIAL_8250_CONSOLE CONFIG_VT_CONSOLE CONFIG_VGA_CONSOLE; do
  grep -qx "$option=y" "$BUILD/.config" || {
    echo "ERROR: Required kernel option is not enabled: $option" >&2
    exit 1
  }
done

make -C "$SOURCE" O="$BUILD" -j"$JOBS" bzImage
KERNEL="$BUILD/arch/x86/boot/bzImage"
[[ -s "$KERNEL" ]] || { echo "ERROR: Kernel build produced no bzImage." >&2; exit 1; }
install -m 0644 "$KERNEL" "$OUT/vmlinuz"
cp "$BUILD/.config" "$OUT/kernel.config"
GCC_VERSION="$(gcc -dumpfullversion -dumpversion)"
MAKE_VERSION="$(make --version | head -n 1)"
LD_VERSION="$(ld --version | head -n 1)"
HOST_OS_RELEASE="$(. /etc/os-release; printf '%s %s' "$ID" "$VERSION_ID")"
GCC_PACKAGE_VERSION="$(dpkg-query -W -f='${Version}' gcc 2>/dev/null || true)"
BINUTILS_PACKAGE_VERSION="$(dpkg-query -W -f='${Version}' binutils 2>/dev/null || true)"
cat > "$OUT/KERNEL-BUILD-INFO.txt" <<INFO
PRODUCT=SelectOS
KERNEL_SOURCE=Linux
KERNEL_VERSION=$VERSION
KERNEL_ARCHIVE=$ARCHIVE
KERNEL_SHA256=$SHA256
KERNEL_CONFIG=config/kernel-x86_64.fragment
SOURCE_DATE_EPOCH=$SOURCE_DATE_EPOCH
KBUILD_BUILD_USER=selectos
KBUILD_BUILD_HOST=reproducible
KBUILD_BUILD_VERSION=1
KCONFIG_NOTIMESTAMP=1
HOST_OS_RELEASE=$HOST_OS_RELEASE
GCC_PACKAGE_VERSION=$GCC_PACKAGE_VERSION
BINUTILS_PACKAGE_VERSION=$BINUTILS_PACKAGE_VERSION
KERNEL_IMAGE=vmlinuz
GCC_VERSION=$GCC_VERSION
MAKE_VERSION=$MAKE_VERSION
LD_VERSION=$LD_VERSION
INFO
(
  cd "$OUT"
  sha256sum vmlinuz kernel.config KERNEL-BUILD-INFO.txt > KERNEL-SHA256SUMS
)
echo "Pinned Linux $VERSION kernel built: $OUT/vmlinuz"
echo "Build inputs and config are recorded in $OUT/KERNEL-BUILD-INFO.txt."
