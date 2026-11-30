#!/usr/bin/env python3
"""End-to-end Native UEFI audit POST and fail-open tests under QEMU/OVMF."""

import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


ROOT = Path(__file__).resolve().parents[1]
TOKEN = "a" * 64
DEVICE_ID = "selectos-ovmf-001"


class AuditHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length)
        self.server.request_record = {
            "method": self.command,
            "path": self.path,
            "token": self.headers.get("X-SelectOS-Audit-Token"),
            "content_type": self.headers.get("Content-Type"),
            "body": body,
            "content_length": self.headers.get("Content-Length"),
            "transfer_encoding": self.headers.get("Transfer-Encoding"),
            "received_at": time.monotonic(),
        }
        self.server.request_event.set()
        if self.server.response_delay:
            time.sleep(self.server.response_delay)
        try:
            response_body = b'{"accepted":true,"duplicate":false}'
            self.send_response(202)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(response_body)))
            self.send_header("Connection", "close")
            self.end_headers()
            self.wfile.write(response_body)
        except (BrokenPipeError, ConnectionResetError):
            # The timeout scenario intentionally cancels the UEFI response.
            pass

    def log_message(self, *_args):
        pass


class AuditServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, delay=0):
        super().__init__(("0.0.0.0", 0), AuditHandler)
        self.response_delay = delay
        self.request_event = threading.Event()
        self.request_record = None


def require_tools():
    tools = (
        "gcc", "ld", "objcopy", "qemu-system-x86_64", "mkfs.vfat",
        "mmd", "mcopy", "mtype", "file",
    )
    missing = [tool for tool in tools if shutil.which(tool) is None]
    if missing:
        raise RuntimeError("Missing QEMU/OVMF test dependencies: " + ", ".join(missing))


def find_efi_build_file(name):
    for prefix in (Path("/usr/lib"), Path("/usr/lib64")):
        if prefix.exists():
            matches = list(prefix.rglob(name))
            if matches:
                return matches[0]
    raise RuntimeError(f"GNU-EFI build file not found: {name}")


def run(command, **kwargs):
    subprocess.run(command, check=True, **kwargs)


def build_efi(work):
    linker_script = find_efi_build_file("elf_x86_64_efi.lds")
    crt = find_efi_build_file("crt0-efi-x86_64.o")
    library_dir = linker_script.parent
    for library in ("libefi.a", "libgnuefi.a"):
        if not (library_dir / library).is_file():
            raise RuntimeError(f"GNU-EFI library missing: {library_dir / library}")

    run(["bash", str(ROOT / "scripts/prepare-uefi-assets.sh"), str(work / "branding")])

    common = [
        "gcc",
        "-I/usr/include/efi",
        "-I/usr/include/efi/x86_64",
        "-I/usr/include/efi/protocol",
        f"-I{ROOT / 'src/uefi'}",
        "-fpic", "-fshort-wchar", "-mno-red-zone",
        "-maccumulate-outgoing-args", "-fno-stack-protector",
        "-march=x86-64", "-mtune=generic",
        "-mno-sse4.1", "-mno-sse4.2", "-mno-avx", "-mno-avx2",
        "-DEFI_FUNCTION_WRAPPER",
    ]

    manager_obj = work / "boot-manager.o"
    audit_obj = work / "native-audit.o"
    child_obj = work / "handoff-child.o"
    run(common + ["-DSELECTOS_QEMU_TEST_DIAGNOSTICS", "-DSELECTOS_BRANDING_ASSETS",
                  "-I", str(work / "branding"), "-c",
                  str(ROOT / "src/uefi/boot-manager.c"), "-o", str(manager_obj)])
    run(common + ["-DSELECTOS_QEMU_TEST_DIAGNOSTICS", "-c",
                  str(ROOT / "src/uefi/native-audit.c"), "-o", str(audit_obj)])
    run(common + ["-c", str(ROOT / "tests/uefi-handoff-child.c"), "-o", str(child_obj)])

    def link(obj, name, extra=()):
        shared = work / f"{name}.so"
        output = work / f"{name}.efi"
        run([
            "ld", "-nostdlib", "-znocombreloc", "-T", str(linker_script),
            "-shared", "-Bsymbolic", str(crt), str(obj), *map(str, extra),
            "-L", str(library_dir), "-lefi", "-lgnuefi", "-o", str(shared),
        ])
        run([
            "objcopy", "-j", ".text", "-j", ".rodata", "-j", ".sdata", "-j", ".data",
            "-j", ".dynamic", "-j", ".dynsym", "-j", ".rel", "-j", ".rela",
            "-j", ".reloc", "-I", "elf64-x86-64", "-O", "efi-app-x86_64",
            str(shared), str(output),
        ])
        description = subprocess.check_output(["file", str(output)], text=True)
        if "PE32+" not in description or "EFI application" not in description:
            raise RuntimeError(f"Not a UEFI application: {description}")
        return output

    manager = link(manager_obj, "selectos-manager", (audit_obj,))
    child = link(child_obj, "handoff-child")
    return manager, child


def qmp_command(stream, name, arguments=None):
    payload = {"execute": name}
    if arguments is not None:
        payload["arguments"] = arguments
    stream.write((json.dumps(payload) + "\r\n").encode())
    while True:
        line = stream.readline()
        if not line:
            raise RuntimeError("QMP connection closed")
        response = json.loads(line)
        if "return" in response:
            return response["return"]
        if "error" in response:
            raise RuntimeError(f"QMP {name} failed: {response['error']}")


def wait_for_serial(proc, serial_log, marker, timeout=60):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            raise RuntimeError(f"QEMU exited before marker {marker}")
        try:
            output = serial_log.read_text(errors="replace")
        except FileNotFoundError:
            output = ""
        if marker in output:
            return output
        time.sleep(0.2)
    raise RuntimeError(f"Timed out waiting for serial marker: {marker}")


def wait_for_child(image, proc, timeout=30):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = subprocess.run(
            ["mtype", "-i", str(image), "::/handoff.ok"],
            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=False,
        )
        if result.returncode == 0:
            if result.stdout.strip() != b"SELECTOS_QEMU_OVMF_HANDOFF_OK":
                raise RuntimeError("Child EFI application wrote an unexpected marker")
            return time.monotonic()
        if proc.poll() is not None:
            raise RuntimeError("QEMU exited before the child handoff marker appeared")
        time.sleep(0.2)
    raise RuntimeError("Timed out waiting for the selected child EFI application")


def make_image(image, manager, child, bootstrap_grub, scenario, port):
    with image.open("wb") as handle:
        handle.truncate(64 * 1024 * 1024)
    run(["mkfs.vfat", "-F", "32", "-n", "SELECTOS", str(image)])
    for directory in (
        "::/EFI", "::/EFI/BOOT", "::/EFI/SelectOS", "::/EFI/ubuntu",
        "::/EFI/debian", "::/EFI/fedora", "::/EFI/Microsoft", "::/EFI/Microsoft/Boot",
        "::/boot", "::/boot/grub",
    ):
        run(["mmd", "-i", str(image), directory])

    config_url = f"http://10.0.2.2:{port}/v1/native/audits"
    if scenario == "malformed-config":
        config_url = f"http://localhost:{port}/v1/native/audits"
    config = (
        f"url={config_url}\n"
        f"device_id={DEVICE_ID}\n"
        f"token={TOKEN}\n"
    )
    config_file = image.parent / f"{scenario}.conf"
    config_file.write_text(config, encoding="ascii")

    grub_cfg = image.parent / f"{scenario}-grub.cfg"
    grub_cfg.write_text(
        "set timeout=0\n"
        "set default=0\n"
        "echo SELECTOS_OVMF_GRUB_CONFIG_LOADED\n"
        "chainloader (hd0)/EFI/SelectOS/selectos.efi\n"
        "echo SELECTOS_GRUB_CHAINLOADER_ACCEPTED\n"
        "boot\n",
        encoding="ascii",
    )
    run(["mcopy", "-i", str(image), str(bootstrap_grub), "::/EFI/BOOT/BOOTX64.EFI"])
    run(["mcopy", "-i", str(image), str(grub_cfg), "::/EFI/BOOT/grub.cfg"])
    run(["mcopy", "-i", str(image), str(grub_cfg), "::/EFI/ubuntu/grub.cfg"])
    run(["mcopy", "-i", str(image), str(grub_cfg), "::/boot/grub/grub.cfg"])
    run(["mcopy", "-i", str(image), str(manager), "::/EFI/SelectOS/selectos.efi"])
    run(["mcopy", "-i", str(image), str(child), "::/EFI/ubuntu/grubx64.efi"])
    run(["mcopy", "-i", str(image), str(child), "::/EFI/debian/grubx64.efi"])
    if scenario in ("ui-config", "show-all"):
        run(["mcopy", "-i", str(image), str(child), "::/EFI/fedora/shimx64.efi"])
    if scenario == "ui-config":
        run(["mcopy", "-i", str(image), str(child), "::/EFI/Microsoft/Boot/bootmgfw.efi"])
    run(["mcopy", "-i", str(image), str(config_file), "::/EFI/SelectOS/native-audit.conf"])
    if scenario in ("ui-config", "show-all"):
        menu_config = {
            "brand": {"name": "Configured SelectOS", "subtitle": "OVMF menu regression"},
            "os": [
                {"match": "ubuntu", "name": "Ubuntu Test", "subtitle": "second by order", "order": 2},
                {"match": "debian", "name": "Debian Test", "subtitle": "first by order", "order": 1},
            ],
            "default": "ubuntu",
            "hide": ["windows"],
            "show_all_entries": False,
        }
        if scenario == "show-all":
            menu_config = {
                "brand": {"name": "Show All SelectOS", "subtitle": "all discovered entries"},
                "os": [{"match": "ubuntu", "name": "Ubuntu First", "order": 1}],
                "default": "ubuntu",
                "hide": [],
                "show_all_entries": True,
            }
        menu_file = image.parent / "select.json"
        menu_file.write_text(json.dumps(menu_config), encoding="ascii")
        run(["mcopy", "-i", str(image), str(menu_file), "::/EFI/SelectOS/select.json"])
    elif scenario == "malformed-config":
        menu_file = image.parent / "select.json"
        menu_file.write_text('{"brand":{"name":"Broken"},"os":[}', encoding="ascii")
        run(["mcopy", "-i", str(image), str(menu_file), "::/EFI/SelectOS/select.json"])


def run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
             scenario, server=None):
    port = server.server_port if server is not None else 18089
    image = work / f"{scenario}.img"
    variables = work / f"{scenario}-OVMF_VARS.fd"
    serial_log = work / f"{scenario}-serial.log"
    qmp_path = work / f"{scenario}-qmp.sock"
    shutil.copyfile(vars_template, variables)
    make_image(image, manager, child, bootstrap_grub, scenario, port)

    command = [
        "qemu-system-x86_64", "-machine", "pc,accel=tcg", "-m", "512",
        "-drive", f"if=pflash,format=raw,readonly=on,file={firmware}",
        "-drive", f"if=pflash,format=raw,file={variables}",
        "-display", "none", "-serial", f"file:{serial_log}",
        "-monitor", "none", "-qmp", f"unix:{qmp_path},server=on,wait=off",
        "-device", "qemu-xhci,id=xhci",
        "-drive", f"if=none,id=stick,format=raw,file={image}",
        "-device", "usb-storage,drive=stick,bus=xhci.0,bootindex=1",
        "-smbios", "type=0,vendor=SelectOS-Test-Firmware,version=9.8.7,date=11/30/2026",
        "-smbios", "type=1,manufacturer=SelectOS-Test-OEM,product=SelectOS-QEMU-Guest,version=Phase2B,serial=UEFI-AUDIT-SYSTEM-1234",
        "-smbios", "type=2,manufacturer=SelectOS-Test-Board,product=SelectOS-QEMU-Motherboard,version=Board-1,serial=UEFI-AUDIT-BOARD-1234",
        "-boot", "order=c", "-no-reboot", "-no-shutdown",
    ]
    if scenario != "no-network":
        command += ["-netdev", "user,id=selectos-net", "-device",
                    "e1000,netdev=selectos-net,mac=52:54:00:12:34:56"]

    proc = subprocess.Popen(command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(10)
    try:
        deadline = time.monotonic() + 20
        while time.monotonic() < deadline:
            if proc.poll() is not None:
                raise RuntimeError(f"QEMU exited before QMP was ready ({scenario})")
            try:
                sock.connect(str(qmp_path))
                break
            except (FileNotFoundError, ConnectionRefusedError):
                time.sleep(0.2)
        else:
            raise RuntimeError(f"Timed out waiting for QMP ({scenario})")
        stream = sock.makefile("rwb", buffering=0)
        greeting = json.loads(stream.readline())
        if "QMP" not in greeting:
            raise RuntimeError(f"Unexpected QMP greeting: {greeting}")
        qmp_command(stream, "qmp_capabilities")

        wait_for_serial(proc, serial_log, "SELECTOS_SCAN_ENTRIES_FOUND")
        wait_for_serial(proc, serial_log, "Enter entry number")
        menu_output = serial_log.read_text(errors="replace")
        if scenario == "ui-config":
            if "Configured SelectOS" not in menu_output or "Debian Test" not in menu_output or \
                    "Ubuntu Test" not in menu_output:
                raise RuntimeError("Configured brand or ordered OS names were not rendered")
            if "Windows Boot Manager" in menu_output:
                raise RuntimeError("select.json hide rule did not hide Windows")
            if "Fedora (shim)" in menu_output:
                raise RuntimeError("show_all_entries=false did not filter unconfigured entries")
            if "SELECTOS_MENU_DEFAULT_SELECTION=2" not in menu_output:
                raise RuntimeError("select.json default did not preselect the ordered Ubuntu entry")
            if "SELECTOS_GOP_READY" not in menu_output:
                raise RuntimeError("OVMF GOP path did not complete background and logo blits")
            qmp_command(stream, "human-monitor-command", {"command-line": "sendkey up"})
        elif scenario == "show-all":
            if "Show All SelectOS" not in menu_output or "Fedora (shim)" not in menu_output:
                raise RuntimeError("show_all_entries did not include unconfigured discovered loaders")
        elif scenario in ("success", "malformed-config"):
            if "SelectOS" not in menu_output or "Multi-boot Selector" not in menu_output or \
                    "Ubuntu (GRUB)" not in menu_output or "Broken" in menu_output:
                raise RuntimeError("Missing/malformed select.json did not use branded fallback")
        else:
            qmp_command(stream, "human-monitor-command", {"command-line": "sendkey 1"})
        time.sleep(0.3)
        qmp_command(stream, "human-monitor-command", {"command-line": "sendkey ret"})
        child_at = wait_for_child(image, proc)
        output = serial_log.read_text(errors="replace")

        if scenario in ("success", "ui-config"):
            if server is None or not server.request_event.wait(2):
                raise RuntimeError(
                    "UEFI did not POST an audit to the test receiver; "
                    "guest serial output follows:\n" + output[-12000:]
                )
            record = server.request_record
            if record["method"] != "POST":
                raise RuntimeError(f"Expected POST, got {record['method']}")
            if record["path"] != "/v1/native/audits":
                raise RuntimeError(f"Unexpected request path: {record['path']}")
            if record["token"] != TOKEN:
                raise RuntimeError("X-SelectOS-Audit-Token did not match the configured token")
            if record["content_type"] != "application/json":
                raise RuntimeError("UEFI audit did not use application/json")
            if record["content_length"] != str(len(record["body"])):
                raise RuntimeError(
                    f"Content-Length mismatch: header={record['content_length']!r}, "
                    f"body={len(record['body'])}"
                )
            if "SELECTOS_AUDIT_POST_ACCEPTED" not in output:
                raise RuntimeError(
                    "UEFI did not complete the successful audit response; "
                    "guest serial output follows:\\n" + output[-12000:]
                )
            if len(record["body"]) > 64 * 1024:
                raise RuntimeError("UEFI audit JSON body exceeded 64 KiB")
            try:
                payload = json.loads(record["body"])
            except json.JSONDecodeError as exc:
                raise RuntimeError(
                    f"Invalid POST body: length={len(record['body'])}, "
                    f"content_length={record['content_length']!r}, "
                    f"transfer_encoding={record['transfer_encoding']!r}, "
                    f"prefix={record['body'][:128]!r}"
                ) from exc
            if payload.get("device_id") != DEVICE_ID:
                raise RuntimeError("Unexpected device_id in UEFI audit JSON")
            if payload.get("boot_mode") != "UEFI":
                raise RuntimeError("Boot mode was not reported as UEFI")
            if not isinstance(payload.get("time_zone_known"), bool):
                raise RuntimeError("Firmware timezone confidence was not reported")
            if payload.get("manufacturer") != "SelectOS-Test-OEM":
                raise RuntimeError(f"SMBIOS Type 1 manufacturer missing: {payload.get('manufacturer')!r}")
            if payload.get("model") != "SelectOS-QEMU-Guest":
                raise RuntimeError(f"SMBIOS Type 1 product missing: {payload.get('model')!r}")
            if payload.get("firmware_vendor") == "" or payload.get("firmware_version") == "":
                raise RuntimeError("UEFI firmware vendor/revision were not inventoried")
            smbios = payload.get("smbios", {})
            if smbios.get("type0", {}).get("vendor") != "SelectOS-Test-Firmware":
                raise RuntimeError("SMBIOS Type 0 vendor was not inventoried")
            if smbios.get("type1", {}).get("serial") != "UEFI-AUDIT-SYSTEM-1234":
                raise RuntimeError("SMBIOS Type 1 serial was not inventoried")
            if smbios.get("type2", {}).get("manufacturer") != "SelectOS-Test-Board":
                raise RuntimeError("SMBIOS Type 2 manufacturer was not inventoried")
            entries = payload.get("boot_entries", [])
            expected_label = "Debian Test" if scenario == "ui-config" else "Ubuntu (GRUB)"
            expected_path = "\\EFI\\debian\\grubx64.efi" if scenario == "ui-config" else "\\EFI\\ubuntu\\grubx64.efi"
            if not entries or entries[0].get("label") != expected_label or \
                    entries[0].get("path") != expected_path or \
                    entries[0].get("selected") is not True:
                raise RuntimeError(f"Selected boot entry not recorded correctly: {entries!r}")
        elif scenario == "timeout":
            if server is None or not server.request_event.wait(2):
                raise RuntimeError("Timeout test did not reach the HTTP receiver")
            record = server.request_record
            elapsed = child_at - record["received_at"]
            if elapsed < 4.5 or elapsed > 9.0:
                raise RuntimeError(f"HTTP timeout was not bounded near 5 seconds: {elapsed:.2f}s")
            if "SELECTOS_AUDIT_FAIL_OPEN" not in output:
                raise RuntimeError("HTTP timeout did not take the fail-open path")
        else:
            if "SELECTOS_AUDIT_FAIL_OPEN" not in output:
                raise RuntimeError(f"{scenario} did not report a fail-open audit result")
            if server is not None and server.request_event.is_set():
                raise RuntimeError(f"{scenario} unexpectedly sent an audit request")

        print(f"PASS: OVMF {scenario} scenario reached the selected child")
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
            diagnostic = stderr.decode(errors="replace")
            if proc.returncode not in (0, -15):
                print(f"QEMU stderr ({scenario}):\n{diagnostic}")
        try:
            qmp_path.unlink()
        except FileNotFoundError:
            pass


def main():
    require_tools()
    firmware = os.environ.get("SELECTOS_OVMF_CODE")
    vars_template = os.environ.get("SELECTOS_OVMF_VARS")
    if not firmware or not vars_template:
        for suffix in ("_4M", ""):
            code = Path(f"/usr/share/OVMF/OVMF_CODE{suffix}.fd")
            variables = Path(f"/usr/share/OVMF/OVMF_VARS{suffix}.fd")
            if code.is_file() and variables.is_file():
                firmware, vars_template = str(code), str(variables)
                break
    if not firmware or not vars_template or not Path(firmware).is_file() or \
            not Path(vars_template).is_file():
        raise RuntimeError("Matching OVMF_CODE and OVMF_VARS firmware images were not found")

    bootstrap_grub = Path(os.environ.get(
        "SELECTOS_QEMU_GRUB", str(ROOT / "dist/native/EFI/BOOT/grubx64.efi")
    ))
    if not bootstrap_grub.is_file():
        raise RuntimeError(f"Signed Native GRUB bootstrap is missing: {bootstrap_grub}")

    with tempfile.TemporaryDirectory(prefix="selectos-uefi-audit-") as temporary:
        work = Path(temporary)
        manager, child = build_efi(work)
        success_server = AuditServer()
        ui_server = AuditServer()
        timeout_server = AuditServer(delay=8)
        success_thread = threading.Thread(target=success_server.serve_forever, daemon=True)
        ui_thread = threading.Thread(target=ui_server.serve_forever, daemon=True)
        timeout_thread = threading.Thread(target=timeout_server.serve_forever, daemon=True)
        success_thread.start()
        ui_thread.start()
        timeout_thread.start()
        try:
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "success", success_server)
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "ui-config", ui_server)
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "show-all", None)
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "no-network", None)
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "unreachable", None)
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "timeout", timeout_server)
            run_case(work, firmware, vars_template, manager, child, bootstrap_grub,
                     "malformed-config", None)
        finally:
            success_server.shutdown()
            ui_server.shutdown()
            timeout_server.shutdown()
            success_server.server_close()
            ui_server.server_close()
            timeout_server.server_close()
    print("QEMU/OVMF Native audit and fail-open tests passed.")


if __name__ == "__main__":
    main()
