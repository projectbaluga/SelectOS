#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="${1:-$ROOT/dist/native/SelectOS-native-experimental.img}"
WORK="$(mktemp -d)"
trap 'rm -rf -- "$WORK"' EXIT
for cmd in qemu-system-x86_64 mcopy cp python3; do
  command -v "$cmd" >/dev/null 2>&1 || { echo "ERROR: missing Native QEMU test dependency: $cmd" >&2; exit 1; }
done
[[ -s "$IMAGE" ]] || { echo "ERROR: Native image not found: $IMAGE" >&2; exit 1; }
# QEMU runs as the invoking (unprivileged) user. Check readability and
# traversal of every parent directory before starting QEMU, so a root-owned
# workspace component is reported directly rather than as a QEMU open error.
[[ -r "$IMAGE" ]] || { echo "ERROR: Native image is not readable by the QEMU test user: $IMAGE" >&2; exit 1; }
IMAGE_DIR="$(dirname "$IMAGE")"
while [[ -n "$IMAGE_DIR" && "$IMAGE_DIR" != "." && "$IMAGE_DIR" != "/" ]]; do
  [[ -x "$IMAGE_DIR" ]] || { echo "ERROR: Native image parent directory is not traversable by the QEMU test user: $IMAGE_DIR" >&2; exit 1; }
  IMAGE_DIR="$(dirname "$IMAGE_DIR")"
done
OVMF_CODE="${SELECTOS_OVMF_CODE:-}"
OVMF_VARS="${SELECTOS_OVMF_VARS:-}"
if [[ -z "$OVMF_CODE" || -z "$OVMF_VARS" ]]; then
  for suffix in _4M ""; do
    code="/usr/share/OVMF/OVMF_CODE${suffix}.fd"
    vars="/usr/share/OVMF/OVMF_VARS${suffix}.fd"
    if [[ -s "$code" && -s "$vars" ]]; then OVMF_CODE="$code"; OVMF_VARS="$vars"; break; fi
  done
fi
[[ -s "$OVMF_CODE" && -s "$OVMF_VARS" ]] || { echo "ERROR: matching OVMF firmware not found." >&2; exit 1; }
cp --reflink=auto "$IMAGE" "$WORK/recovery.img"
cat > "$WORK/recovery-grub.cfg" <<'GRUB'
set timeout=0
set default=1
menuentry "SelectOS Native runtime (UKI)" {
    chainloader /EFI/SelectOS/selectos-native.efi
    boot
}
menuentry "SelectOS Native recovery console (UKI)" {
    chainloader /EFI/SelectOS/selectos-recovery.efi
    boot
}
menuentry "SelectOS UEFI OS loader menu (experimental)" {
    chainloader /EFI/SelectOS/selectos.efi
    boot
}
GRUB
# The ESP starts at 1 MiB in the image builder. Patch only the disposable
# recovery-test copy so the test selects recovery without timing-dependent
# key injection or changing the artifact being tested.
mcopy -o -i "$WORK/recovery.img@@1048576" "$WORK/recovery-grub.cfg" ::/boot/grub/grub.cfg
python3 - "$IMAGE" "$WORK/recovery.img" "$OVMF_CODE" "$OVMF_VARS" "$WORK" <<'PY'
import os, socket, subprocess, sys, time, shutil
normal_image, recovery_image, firmware, vars_template, work = sys.argv[1:]
def run_case(image, label, marker, shell_probe=False):
    sock_path = os.path.join(work, label + ".serial")
    vars_path = os.path.join(work, label + ".vars.fd")
    shutil.copyfile(vars_template, vars_path)
    try: os.unlink(sock_path)
    except FileNotFoundError: pass
    cmd = [
        "qemu-system-x86_64", "-machine", "pc,accel=tcg", "-m", "1024",
        "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}",
        "-drive", f"if=pflash,format=raw,file={vars_path}",
        "-drive", f"if=none,id=usb-disk,format=raw,file={image}",
        "-device", "qemu-xhci,id=xhci",
        "-device", "usb-storage,drive=usb-disk,bus=xhci.0,bootindex=1",
        "-display", "none", "-monitor", "none",
        "-serial", f"unix:{sock_path},server=on,wait=off",
        "-no-reboot", "-no-shutdown",
    ]
    proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    serial = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    serial.settimeout(0.2)
    output = bytearray()
    connected = False
    deadline = time.time() + 90
    menu_quit_sent = False
    try:
        while time.time() < deadline:
            if proc.poll() is not None:
                raise RuntimeError(f"{label}: QEMU exited before marker {marker!r}")
            if not connected:
                try:
                    serial.connect(sock_path)
                    connected = True
                except (FileNotFoundError, ConnectionRefusedError):
                    time.sleep(0.1)
                    continue
            try:
                chunk = serial.recv(4096)
                if chunk: output.extend(chunk)
            except socket.timeout:
                pass
            except BlockingIOError:
                pass
            if label == "native-normal" and not menu_quit_sent and b"Piliin ang entry number:" in output:
                serial.sendall(b"q\n")
                menu_quit_sent = True
            if marker.encode() in output:
                break
            if b"Kernel panic" in output or b"VFS: Unable to mount root" in output:
                raise RuntimeError(f"{label}: kernel failed before PID 1 marker:\n{output.decode(errors='replace')}")
        else:
            raise RuntimeError(f"{label}: timed out waiting for {marker!r}; serial:\n{output.decode(errors='replace')}")
        if b"[SelectOS] Native PID 1 started." not in output:
            raise RuntimeError(f"{label}: PID 1 startup marker was not observed")
        if label == "native-normal" and not menu_quit_sent:
            raise RuntimeError("normal UKI did not discover an allowlisted EFI loader or display its menu; captured serial output:\\n" + output.decode(errors="replace"))
        if label == "native-normal" and b"Recovery console requested" in output:
            raise RuntimeError("normal UKI unexpectedly entered the recovery path")
        if shell_probe:
            serial.sendall(b"printf 'SELECTOS_RECOVERY_\\nSHELL_OK\\n' | tr -d '\\n'\n")
            probe_deadline = time.time() + 10
            while time.time() < probe_deadline:
                try:
                    chunk = serial.recv(4096)
                    if chunk: output.extend(chunk)
                except socket.timeout:
                    pass
                if b"SELECTOS_RECOVERY_SHELL_OK" in output:
                    break
            else:
                raise RuntimeError("recovery shell did not execute an interactive command:\n" + output.decode(errors="replace"))
        print(f"{label}: reached expected Native marker" + (" and interactive shell probe" if shell_probe else ""))
    finally:
        serial.close()
        if proc.poll() is None:
            proc.terminate()
            try: proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill(); proc.wait(timeout=5)
        stderr = proc.communicate()[1]
        if stderr:
            print(f"{label} QEMU stderr: " + stderr.decode(errors="replace"), file=sys.stderr)
        try: os.unlink(sock_path)
        except FileNotFoundError: pass
run_case(normal_image, "native-normal", "EFI discovery is read-only and menu selection is diagnostic only.")
run_case(recovery_image, "native-recovery", "[SelectOS] Recovery console requested:", True)
PY
echo "Full Native GPT/ESP QEMU boot and recovery tests passed."
