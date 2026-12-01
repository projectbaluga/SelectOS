#!/usr/bin/env bash
set -Eeuo pipefail
# boot/select.img is prebuilt; source changes take effect only after this helper runs.
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
SRC="$ROOT/src/selectos-runtime"
IMAGE="${1:-$ROOT/boot/select.img}"
[[ -f "$IMAGE" ]] || { echo "Initramfs not found: $IMAGE" >&2; exit 1; }
command -v go >/dev/null || { echo "Go is required." >&2; exit 1; }
command -v zstd >/dev/null || { echo "zstd is required." >&2; exit 1; }
command -v cpio >/dev/null || { echo "cpio is required." >&2; exit 1; }
TMP="$(mktemp -d)"
cleanup(){ rm -rf "$TMP"; }
trap cleanup EXIT
(cd "$SRC" && CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags="-s -w" -o "$TMP/init" .)
mkdir "$TMP/root"
zstd -q -d -c "$IMAGE" | (cd "$TMP/root" && cpio -idm --quiet --no-absolute-filenames)
install -m 0755 "$TMP/init" "$TMP/root/init"
(
  cd "$TMP/root"
  find . -print0 | cpio --null -o --format=newc --owner=0:0 --quiet
) | zstd -19 -T0 -q -o "$TMP/select.img"
chmod --reference="$IMAGE" "$TMP/select.img"
mv "$TMP/select.img" "$IMAGE"
echo "Updated only /init in $IMAGE"
