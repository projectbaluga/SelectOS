#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "$0")/../../../" && pwd)"
SRC="$ROOT/src/selectos-runtime"
W="$(mktemp -d)"; M=""; L=""
cleanup(){ set +e; [[ -n "$M" ]] && umount "$M"; [[ -n "$L" ]] && losetup -d "$L"; rm -rf "$W"; }
trap cleanup EXIT
(( EUID == 0 )) || { echo "Run with sudo." >&2; exit 1; }
apt-get update
DEBIAN_FRONTEND=noninteractive apt-get install -y golang-go cpio zstd dosfstools parted util-linux busybox-static shim-signed grub-efi-amd64-signed linux-image-generic kexec-tools
cd "$SRC"; CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -ldflags="-s -w" -o "$W/init" .
K="$(find /boot -maxdepth 1 -type f -name 'vmlinuz-*-generic' | sort -V | tail -1)"
if [[ -z "$K" ]]; then
  K="$(find /boot -maxdepth 1 -type f -name 'vmlinuz-*' | sort -V | tail -1)"
fi
S="$(find -L /usr/lib/shim /usr/lib/grub -type f -name 'shimx64.efi.signed' 2>/dev/null | head -1)"
G="$(find -L /usr/lib/shim /usr/lib/grub -type f -name 'grubx64.efi.signed' 2>/dev/null | head -1)"
MM="$(find -L /usr/lib/shim /usr/lib/grub -type f \( -name 'mmx64.efi' -o -name 'mmx64.efi.signed' \) 2>/dev/null | head -1)"
[[ -s "$K" && -s "$S" && -s "$G" && -s "$MM" ]] || { echo "Signed Ubuntu boot payloads missing." >&2; exit 1; }
mkdir -p "$W/root"/{bin,sbin,dev,proc,sys,run,lib/modules}
mknod -m 600 "$W/root/dev/console" c 5 1
mknod -m 666 "$W/root/dev/null" c 1 3
install -m755 /bin/busybox "$W/root/bin/busybox"
for a in sh mount umount mkdir mknod modprobe reboot poweroff cat ls ip udhcpc; do ln -s busybox "$W/root/bin/$a"; done
cat > "$W/root/bin/udhcpc.script" <<'EOF'
#!/bin/sh
case "$1" in
  deconfig)
    ip addr flush dev "$interface"
    ip route del default dev "$interface" 2>/dev/null || true
    ;;
  bound|renew)
    ip addr flush dev "$interface"
    mask=${subnet:-255.255.255.0}
    prefix=0
    old_ifs="$IFS"; IFS=.
    set -- $mask
    IFS="$old_ifs"
    for octet in "$@"; do
      n="$octet"
      while [ "$n" -gt 0 ]; do
        prefix=$((prefix + (n & 1)))
        n=$((n >> 1))
      done
    done
    ip addr add "$ip/$prefix" dev "$interface"
    if [ -n "$router" ]; then
      set -- $router
      ip route replace default via "$1" dev "$interface"
    fi
    if [ -n "$dns" ]; then
      mkdir -p /etc
      : > /etc/resolv.conf
      for server in $dns; do
        echo "nameserver $server" >> /etc/resolv.conf
      done
    fi
    ;;
esac
EOF
chmod 755 "$W/root/bin/udhcpc.script"
# udhcpc is a BusyBox applet; install and verify the applet symlink and lease hook.
ln -sf busybox "$W/root/bin/udhcpc"
[[ -x "$W/root/bin/udhcpc.script" ]] || { echo "udhcpc.script missing or not executable." >&2; exit 1; }
[[ -L "$W/root/bin/udhcpc" ]] || { echo "BusyBox udhcpc applet link missing." >&2; exit 1; }
ln -s ../bin/busybox "$W/root/sbin/modprobe"
install -m755 "$W/init" "$W/root/init"
KV="$(basename "$K" | sed 's/^vmlinuz-//')"
if [[ -d "/lib/modules/$KV" ]]; then
  MODSRC="/lib/modules/$KV"
  MODDST="$W/root/lib/modules/$KV"
  mkdir -p "$MODDST/kernel"
  # Copy only the subtrees the runtime needs:
  for d in \
    kernel/drivers/ata kernel/drivers/block kernel/drivers/nvme kernel/drivers/net \
    kernel/drivers/scsi kernel/drivers/cdrom \
    kernel/drivers/usb kernel/drivers/hid \
    kernel/drivers/virtio kernel/drivers/video \
    kernel/fs kernel/fs/nls kernel/lib kernel/crypto kernel/arch; do
    if [[ -d "$MODSRC/$d" ]]; then
      mkdir -p "$MODDST/$(dirname "$d")"
      cp -a "$MODSRC/$d" "$MODDST/$d"
    fi
  done
  # Copy module metadata files needed by depmod/modprobe
  for f in modules.builtin modules.builtin.modinfo modules.order; do
    [[ -f "$MODSRC/$f" ]] && cp -a "$MODSRC/$f" "$MODDST/$f"
  done
  depmod -b "$W/root" "$KV" || true
fi
install -m755 "$(command -v kexec)" "$W/root/sbin/kexec"
ldd "$(command -v kexec)" | awk '/=> \//{print $3} /^\//{print $1}' | while read -r x; do [[ -f "$x" ]] || continue; mkdir -p "$W/root$(dirname "$x")"; cp -L "$x" "$W/root$x"; done
(cd "$W/root" && find . -print0 | cpio --null -o --format=newc --owner=0:0 | zstd -19 -T0 > "$W/GATE.IMG")
mkdir -p "$ROOT/dist"; IMG="$ROOT/dist/selectos-source.img"
dd if=/dev/zero of="$IMG" bs=1M count=512 status=none
parted -s "$IMG" mklabel msdos; parted -s "$IMG" mkpart primary fat32 1MiB 100%; parted -s "$IMG" set 1 boot on; parted -s "$IMG" set 1 esp on || true
L="$(losetup --find --show --partscan "$IMG")"; P="$(printf '%sp1' "$L")"
for i in {1..10}; do [[ -b "$P" ]] && break; sleep 1; done
[[ -b "$P" ]] || { echo "Partition node unavailable." >&2; exit 1; }
mkfs.vfat -F32 -n SELECTOS "$P"; M="$(mktemp -d)"; mount "$P" "$M"
mkdir -p "$M/BOOT" "$M/EFI/BOOT"
install -m644 "$K" "$M/BOOT/VMLINUZ"; install -m644 "$W/GATE.IMG" "$M/BOOT/GATE.IMG"
install -m644 "$S" "$M/EFI/BOOT/BOOTX64.EFI"; install -m644 "$G" "$M/EFI/BOOT/GRUBX64.EFI"; install -m644 "$MM" "$M/EFI/BOOT/MMX64.EFI"
sync; echo "Created $IMG"
