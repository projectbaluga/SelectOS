#!/usr/bin/env bash
set -Eeuo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="$(mktemp -d)"
cleanup() { rm -rf -- "$WORK"; }
trap cleanup EXIT

for cmd in gcc ld objcopy qemu-system-x86_64 mkfs.vfat mmd mcopy mtype python3 timeout; do
  command -v "$cmd" >/dev/null 2>&1 || {
    echo "ERROR: Missing QEMU/OVMF test dependency: $cmd" >&2
    exit 1
  }
done
OVMF_CODE="${SELECTOS_OVMF_CODE:-}"
OVMF_VARS="${SELECTOS_OVMF_VARS:-}"
if [[ -z "$OVMF_CODE" || -z "$OVMF_VARS" ]]; then
  for suffix in _4M ""; do
    candidate_code="/usr/share/OVMF/OVMF_CODE${suffix}.fd"
    candidate_vars="/usr/share/OVMF/OVMF_VARS${suffix}.fd"
    if [[ -s "$candidate_code" && -s "$candidate_vars" ]]; then
      OVMF_CODE="$candidate_code"
      OVMF_VARS="$candidate_vars"
      break
    fi
  done
fi
[[ -s "$OVMF_CODE" && -s "$OVMF_VARS" ]] || {
  echo "ERROR: Matching OVMF_CODE and OVMF_VARS firmware images were not found." >&2
  exit 1
}
cp "$OVMF_VARS" "$WORK/OVMF_VARS.fd"

LDS="$(find /usr/lib /usr/lib64 -type f -name elf_x86_64_efi.lds -print -quit 2>/dev/null)"
CRT="$(find /usr/lib /usr/lib64 -type f -name crt0-efi-x86_64.o -print -quit 2>/dev/null)"
[[ -n "$LDS" && -n "$CRT" ]] || { echo "ERROR: GNU-EFI linker files not found." >&2; exit 1; }
LIBDIR="$(dirname "$LDS")"
[[ -s "$LIBDIR/libefi.a" && -s "$LIBDIR/libgnuefi.a" ]] || { echo "ERROR: GNU-EFI libraries missing." >&2; exit 1; }

build_efi() {
  local src="$1" out="$2" name="$3"
  local extra_flags=()
  if [[ "$name" == "boot-manager" ]]; then
    extra_flags+=(-DSELECTOS_QEMU_TEST_DIAGNOSTICS)
  fi
  gcc -I/usr/include/efi -I/usr/include/efi/x86_64 -I/usr/include/efi/protocol \
    -fpic -fshort-wchar -mno-red-zone -maccumulate-outgoing-args -fno-stack-protector \
    -march=x86-64 -mtune=generic -mno-sse4.1 -mno-sse4.2 -mno-avx -mno-avx2 \
    -DEFI_FUNCTION_WRAPPER -I"$ROOT/src/uefi" "${extra_flags[@]}" -c "$src" -o "$WORK/$name.o"
  ld -nostdlib -znocombreloc -T "$LDS" -shared -Bsymbolic \
    "$CRT" "$WORK/$name.o" $([[ "$name" == "boot-manager" ]] && printf "%s" "$WORK/native-audit.o") -L"$LIBDIR" -lefi -lgnuefi -o "$WORK/$name.so"
  objcopy -j .text -j .sdata -j .data -j .dynamic -j .dynsym \
    -j .rel -j .rela -j .reloc -I elf64-x86-64 -O efi-app-x86_64 \
    "$WORK/$name.so" "$out"
  file "$out" | grep -q 'PE32+.*EFI.*application.*x86-64'
}
gcc -I/usr/include/efi -I/usr/include/efi/x86_64 -I/usr/include/efi/protocol -I"$ROOT/src/uefi" \
  -fpic -fshort-wchar -mno-red-zone -maccumulate-outgoing-args -fno-stack-protector \
  -march=x86-64 -mtune=generic -mno-sse4.1 -mno-sse4.2 -mno-avx -mno-avx2 \
  -DEFI_FUNCTION_WRAPPER -DSELECTOS_QEMU_TEST_DIAGNOSTICS -c "$ROOT/src/uefi/native-audit.c" -o "$WORK/native-audit.o"
build_efi "$ROOT/src/uefi/boot-manager.c" "$WORK/selectos.efi" boot-manager
build_efi "$ROOT/tests/uefi-handoff-child.c" "$WORK/grubx64.efi" handoff-child

# Use the distribution-signed GRUB EFI binary staged for the Native image as
# the firmware fallback. GRUB then chainloads the
# freshly-built SelectOS manager, isolating the manager test from OVMF's
# direct loading of a GNU-EFI PE/COFF binary.
BOOTSTRAP_GRUB="${SELECTOS_QEMU_GRUB:-$ROOT/dist/native/EFI/BOOT/grubx64.efi}"
[[ -s "$BOOTSTRAP_GRUB" ]] || {
  echo "ERROR: Expected distribution-signed Native GRUB EFI bootstrap binary is missing: $BOOTSTRAP_GRUB" >&2
  exit 1
}
cp "$BOOTSTRAP_GRUB" "$WORK/BOOTX64.EFI"
echo "SelectOS EFI PE/COFF headers:" >&2
objdump -p "$WORK/selectos.efi" >&2
 echo "SelectOS EFI section table:" >&2
objdump -h "$WORK/selectos.efi" >&2
cat > "$WORK/grub.cfg" <<'GRUB'
set timeout=0
set default=0
echo SELECTOS_OVMF_GRUB_CONFIG_LOADED
set root=(hd0)
echo SELECTOS_GRUB_ROOT=$root
echo SELECTOS_GRUB_FILE_LOOKUP_BEGIN
ls -l (hd0)/EFI/SelectOS/
echo SELECTOS_GRUB_FILE_LOOKUP_DONE
chainloader (hd0)/EFI/SelectOS/selectos.efi
echo SELECTOS_GRUB_CHAINLOADER_ACCEPTED
boot
GRUB

truncate -s 64M "$WORK/uefi-test.img"
# A whole-device FAT32 removable-media volume exercises the UEFI fallback
# path without depending on GPT/ESP partition auto-discovery.
FAT_IMAGE="$WORK/uefi-test.img"
mkfs.vfat -F 32 -n SELECTOS "$FAT_IMAGE"
mmd -i "$FAT_IMAGE" ::/EFI
mmd -i "$FAT_IMAGE" ::/EFI/BOOT
mmd -i "$FAT_IMAGE" ::/EFI/SelectOS
mmd -i "$FAT_IMAGE" ::/EFI/ubuntu
mmd -i "$FAT_IMAGE" ::/boot
mmd -i "$FAT_IMAGE" ::/boot/grub
mcopy -i "$FAT_IMAGE" "$WORK/BOOTX64.EFI" ::/EFI/BOOT/BOOTX64.EFI
mcopy -i "$FAT_IMAGE" "$WORK/grub.cfg" ::/EFI/BOOT/grub.cfg
mcopy -i "$FAT_IMAGE" "$WORK/grub.cfg" ::/EFI/ubuntu/grub.cfg
mcopy -i "$FAT_IMAGE" "$WORK/grub.cfg" ::/boot/grub/grub.cfg
mcopy -i "$FAT_IMAGE" "$WORK/selectos.efi" ::/EFI/SelectOS/selectos.efi
mcopy -i "$FAT_IMAGE" "$WORK/grubx64.efi" ::/EFI/ubuntu/grubx64.efi
AUDIT_CASE="${SELECTOS_QEMU_AUDIT_CASE:-handoff}"
if [[ "$AUDIT_CASE" != "missing" && "$AUDIT_CASE" != "handoff" ]]; then
  AUDIT_URL="http://10.0.2.2:18765/v1/native/audits"
  AUDIT_TOKEN="selectos-qemu-audit-token-0123456789abcdef"
  [[ "$AUDIT_CASE" != "unreachable" ]] || AUDIT_URL="http://10.0.2.2:18766/v1/native/audits"
  [[ "$AUDIT_CASE" != "malformed" ]] || AUDIT_TOKEN="short"
  printf "url=%s\ndevice_id=selectos-qemu-0001\ntoken=%s\n" "$AUDIT_URL" "$AUDIT_TOKEN" > "$WORK/audit.conf"
  mcopy -i "$FAT_IMAGE" "$WORK/audit.conf" ::/EFI/SelectOS/audit.conf
fi
mdir -i "$FAT_IMAGE" ::/EFI/BOOT
mdir -i "$FAT_IMAGE" ::/EFI/SelectOS
mdir -i "$FAT_IMAGE" ::/EFI/ubuntu

python3 - "$WORK/uefi-test.img" "$OVMF_CODE" "$WORK/OVMF_VARS.fd" "$WORK/serial.log" "$WORK" <<'PY'
import http.server, json, os, socket, subprocess, sys, threading, time
image, firmware, variables, serial_log, work = sys.argv[1:6]
scenario = os.environ.get("SELECTOS_QEMU_AUDIT_CASE", "handoff")
token = "selectos-qemu-audit-token-0123456789abcdef"
received = threading.Event()
captured = {}
errors = []
class Receiver(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        try:
            body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
            if self.path != "/v1/native/audits": raise AssertionError("wrong POST path")
            if self.headers.get("X-SelectOS-Audit-Token") != token: raise AssertionError("wrong audit token")
            if self.headers.get("Content-Type") != "application/json": raise AssertionError("wrong content type")
            payload = json.loads(body.decode("utf-8"))
            if not payload.get("audit_id") or not payload.get("device_id"): raise AssertionError("empty audit payload")
            if scenario == "success" and (not payload.get("firmware_vendor") or not payload.get("boot_entries") or not payload["boot_entries"][0].get("label") or not payload["boot_entries"][0].get("path")): raise AssertionError("firmware/selected-entry inventory missing")
            if scenario == "success" and (payload.get("baseboard_manufacturer") != "SelectOS Test Board" or payload.get("baseboard_product") != "SelectOS Test Board"): raise AssertionError("SMBIOS baseboard data missing")
            if scenario == "success" and (payload.get("manufacturer") != "SelectOS Test OEM" or payload.get("model") != "SelectOS QEMU System"): raise AssertionError("SMBIOS system data missing")
            if scenario == "success" and (payload.get("bios_vendor") != "SelectOS Test BIOS" or payload.get("bios_version") != "0.1"): raise AssertionError("SMBIOS BIOS data missing")
            captured["payload"] = payload
            received.set()
            if scenario == "timeout": time.sleep(12)
            self.send_response(202); self.end_headers(); self.wfile.write(b'{"accepted":true}')
        except Exception as exc:
            errors.append(str(exc)); received.set()
            try: self.send_response(400); self.end_headers()
            except Exception: pass
    def log_message(self, *_): pass
server = None
if scenario not in ("handoff", "unreachable"):
    server = http.server.ThreadingHTTPServer(("0.0.0.0", 18765), Receiver)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
qmp_path = os.path.join(work, "qmp.sock")
cmd = [
    "qemu-system-x86_64", "-machine", "pc,accel=tcg", "-m", "512",
    "-device", "virtio-rng-pci", "-netdev", "user,id=net0", "-device", "e1000,netdev=net0",
    "-smbios", "type=0,vendor=SelectOS Test BIOS,version=0.1",
    "-smbios", "type=1,manufacturer=SelectOS Test OEM,product=SelectOS QEMU System",
    "-smbios", "type=2,manufacturer=SelectOS Test Board,product=SelectOS Test Board",
    "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}",
    "-drive", f"if=pflash,format=raw,file={variables}",
    "-display", "none", "-serial", f"file:{serial_log}",
    "-monitor", "none", "-qmp", f"unix:{qmp_path},server=on,wait=off",
    # Whole-device FAT32 USB media exercises the standard UEFI
    # removable-media fallback path (\\EFI\\BOOT\\BOOTX64.EFI).
    "-device", "qemu-xhci,id=xhci",
    "-drive", f"if=none,id=stick,format=raw,file={image}",
    "-device", "usb-storage,drive=stick,bus=xhci.0,bootindex=1",
    "-boot", "order=c",
    "-no-reboot", "-no-shutdown",
]
proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
sock.settimeout(10)
try:
    deadline = time.time() + 20
    while time.time() < deadline:
        if proc.poll() is not None:
            raise RuntimeError("QEMU exited before QMP became ready")
        try:
            sock.connect(qmp_path)
            break
        except (FileNotFoundError, ConnectionRefusedError):
            time.sleep(0.2)
    else:
        raise RuntimeError("Timed out waiting for QEMU QMP socket")
    stream = sock.makefile("rwb", buffering=0)
    greeting = json.loads(stream.readline())
    if "QMP" not in greeting:
        raise RuntimeError(f"Unexpected QMP greeting: {greeting}")
    def qmp(command, arguments=None):
        payload = {"execute": command}
        if arguments is not None:
            payload["arguments"] = arguments
        stream.write((json.dumps(payload) + "\r\n").encode())
        while True:
            response = json.loads(stream.readline())
            if "return" in response:
                return response["return"]
            if "error" in response:
                raise RuntimeError(f"QMP {command} failed: {response['error']}")
    qmp("qmp_capabilities")
    # Wait for the manager's scan result instead of guessing when firmware
    # startup and the menu will finish. A zero-entry result is an immediate,
    # useful failure rather than a blind keypress into GRUB's fallback shell.
    deadline = time.time() + 60
    scan_result = None
    while time.time() < deadline:
        if proc.poll() is not None:
            raise RuntimeError("QEMU exited before the SelectOS scan completed")
        try:
            with open(serial_log, "r", errors="replace") as log:
                output = log.read()
        except FileNotFoundError:
            output = ""
        if "SELECTOS_SCAN_ENTRIES_FOUND" in output:
            scan_result = "found"
            break
        if "SELECTOS_SCAN_ZERO_ENTRIES" in output:
            scan_result = "empty"
            break
        time.sleep(0.2)
    if scan_result is None:
        raise RuntimeError("Timed out waiting for SelectOS filesystem scan diagnostics")
    if scan_result == "empty":
        raise RuntimeError("SelectOS started but discovered zero allowlisted EFI loaders")
    qmp("human-monitor-command", {"command-line": "sendkey 1"})
    time.sleep(0.3)
    qmp("human-monitor-command", {"command-line": "sendkey ret"})

    # Poll the FAT marker itself: this is the authoritative proof that the
    # child EFI application executed, not merely that QMP accepted key input.
    deadline = time.time() + 30
    while time.time() < deadline:
        result = subprocess.run(
            ["mtype", "-i", image, "::/handoff.ok"],
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=False,
        )
        if result.returncode == 0:
            if result.stdout.strip() != b"SELECTOS_QEMU_OVMF_HANDOFF_OK":
                raise RuntimeError("Child EFI application wrote an unexpected marker")
            break
        if proc.poll() is not None:
            raise RuntimeError("QEMU exited before the child EFI handoff marker appeared")
        time.sleep(0.25)
    else:
        raise RuntimeError("Timed out waiting for child EFI handoff marker")
    if scenario == "success":
        if not received.wait(20): raise RuntimeError("mock HTTP receiver did not receive POST")
        if errors: raise RuntimeError("; ".join(errors))
        if not captured.get("payload"): raise RuntimeError("receiver captured no payload")
    elif scenario == "timeout":
        if not received.wait(2): raise RuntimeError("delayed receiver did not observe POST")
    elif scenario in ("missing", "malformed", "unreachable"):
        if received.is_set(): raise RuntimeError("unexpected POST in " + scenario)
    with open(serial_log, "r", errors="replace") as log: audit_output = log.read()
    if scenario == "missing" and "SELECTOS_AUDIT_CONFIG_MISSING" not in audit_output:
        raise RuntimeError("missing-config fail-open marker absent")
    if scenario in ("malformed", "unreachable", "timeout") and "SELECTOS_AUDIT_ATTEMPT_FAILED" not in audit_output:
        raise RuntimeError("audit failure fail-open marker absent")
    if scenario == "success" and "SELECTOS_AUDIT_POST_ACCEPTED" not in audit_output:
        raise RuntimeError("successful audit marker absent")
finally:
    try:
        sock.close()
    except Exception:
        pass
    if proc.poll() is None:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
    _, stderr = proc.communicate()
    if stderr:
        print("QEMU stderr: " + stderr.decode(errors="replace"), file=sys.stderr)
    if os.path.exists(serial_log):
        with open(serial_log, "r", errors="replace") as serial:
            output = serial.read()
        if output:
            print("QEMU serial output:\\n" + output, file=sys.stderr)
    if server:
        server.shutdown()
        server.server_close()
    try:
        os.unlink(qmp_path)
    except FileNotFoundError:
        pass
PY

if ! mtype -i "$FAT_IMAGE" ::/handoff.ok > "$WORK/handoff.txt" 2>/dev/null; then
  echo "ERROR: QEMU/OVMF did not create the child-loader handoff marker." >&2
  echo "The firmware boot, menu input, or LoadImage/StartImage path did not complete." >&2
  if mtype -i "$FAT_IMAGE" ::/selectos-debug.log > "$WORK/manager-debug.txt" 2>/dev/null; then
    echo "SelectOS test-only filesystem diagnostics:" >&2
    cat "$WORK/manager-debug.txt" >&2
  else
    echo "No SelectOS manager diagnostic file was written; firmware may not have launched BOOTX64.EFI." >&2
  fi
  exit 1
fi
grep -qx 'SELECTOS_QEMU_OVMF_HANDOFF_OK' "$WORK/handoff.txt"
echo "QEMU/OVMF UEFI handoff integration test passed."
