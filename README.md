# SelectOS

Lightweight UEFI multi-boot selector transitioning from the bundled legacy Gate/Gbox runtime toward a native SelectOS runtime.

![Rendering of the actual SelectOS UEFI console menu](docs/images/preview.svg)

*Rendering of the actual text-mode console output from `src/uefi/boot-manager.c`; not a live QEMU screenshot.*

## How it works

Think of SelectOS as a receptionist in a lobby: it welcomes you, checks which destinations are available, asks where you want to go, records a brief visit report, and then directs you to that destination.

1. **Welcome:** When the computer powers on and starts the SelectOS UEFI manager, SelectOS greets you with its boot menu.
2. **Check the available destinations:** It looks through UEFI-readable filesystems for a known, supported operating-system loader. This is a read-only check; it does not install or change an operating system.
3. **Show the choices:** SelectOS displays a branded UEFI menu. Use the Up/Down arrows and Enter to choose an operating system; digit-plus-Enter remains available as a fallback, and `q` or Esc returns to GRUB. The logo is drawn through GOP when available, without changing the firmware graphics mode; otherwise the menu uses branded text mode.
4. **Send one brief audit report:** After a valid choice, SelectOS makes one attempt to send a read-only startup report to the locally deployed Control Center over the local network. The report describes the boot and selected loader. This is fail-open: if the Control Center is unavailable or the report cannot be sent, boot still continues. The HTTP wait is bounded by a 5-second timeout per request/response operation (with a bounded cancellation-cleanup grace period).
5. **Hand over control:** SelectOS starts the loader you chose and hands control to that operating system.

### What it deliberately does NOT do

- **No login:** SelectOS does not ask you to sign in before choosing an operating system.
- **No internet:** The audit is intended for the local Control Center on your LAN; internet access is not required.
- **No NVRAM or disk changes:** The normal scan and audit flow does not change firmware boot settings or write to disk. (Builds with test diagnostics enabled can write a diagnostic log.)
- **No repeated reports:** It attempts only one audit report per SelectOS manager run, not a recurring heartbeat or continuous stream of reports.

**In one sentence:** SelectOS is a simple UEFI receptionist that shows the operating systems it can find, makes one best-effort local audit report, and then starts the one you choose.

```mermaid
flowchart TD
    A["Power on: SelectOS greets the user"] --> B["Read-only scan for installed OS loaders"]
    B --> C["Show branded configurable menu"]
    C --> D["User chooses an OS"]
    D --> E["Attempt one audit report to local Control Center"]
    E --> F{"Control Center responds?"}
    F -->|"Yes"| G["Continue boot"]
    F -->|"No: fail open"| G
    G --> H["Hand off to the chosen OS"]
```

**Authentication decision:** central authentication is deferred. Boot and local OS selection must not depend on the Debian auth server, PostgreSQL, LAN, or internet access.

> **Legacy limitation:** the compatibility image still uses the prebuilt Gate/Gbox initramfs from `gate-test.img.gz`, including its old login/UI behavior. Its complete source and reproducible build recipe are not available, so that image is not the login-free release. See [the migration plan](docs/NO-LOGIN-MIGRATION.md).

## Native first milestone

The initial Native product scope is intentionally small: once per SelectOS startup, collect a basic PC/boot audit, send it to a locally deployed Control Center over the LAN, then continue to the selected existing OS. No in-OS agent, periodic heartbeat, continuous monitoring, hypervisor, cloud service, or internet dependency is part of this milestone. The audit must not block boot if the local Control Center is unavailable.

See [Native local one-time audit scope](docs/NATIVE-LOCAL-AUDIT-SCOPE.md) for the exact target and current implementation gaps.

## Native UEFI menu configuration

The manager reads `\EFI\SelectOS\select.json` from the same ESP volume it was loaded from. It supports `brand.name`/`brand.subtitle`, `os[]` match/name/subtitle/order rules, `default`, `hide[]`, and `show_all_entries` (false limits the menu to configured matches; true also shows other discovered allowlisted loaders). A missing or malformed file falls back to the built-in SelectOS header and loader labels. The manager does not write configuration or NVRAM. The logo is generated at build time from `assets/branding/svg/selectos-mark.svg`, embedded in the EFI application, and rendered through GOP only when the protocol and blit operations succeed.

## Boot components

| Component | Current state |
|---|---|
| UEFI / GRUB | Distribution-signed shim, GRUB and MokManager packages are staged independently for the Native image |
| Kernel | Pinned Linux 6.18.65 source archive and tracked x86_64 configuration |
| Native initramfs | Experimental BusyBox PID 1, deterministic archive and local recovery shell |
| UEFI selector | Experimental GNU-EFI app with `select.json` branding/rules, arrow-key and digit selection, embedded GOP logo, and LoadImage/StartImage handoff |
| Authentication | Deferred; not a boot dependency |

## Legacy compatibility image

The legacy image builder requires explicit opt-in:

```bash
sudo apt-get update
sudo apt-get install -y parted dosfstools util-linux
sudo SELECTOS_ALLOW_LEGACY_GATE_RUNTIME=1 bash scripts/build-image.sh
```

Do not flash this compatibility artifact expecting the legacy Gbox login to be gone.

## Experimental native image

The image workflow builds a separate `SelectOS-native-experimental` artifact. The Native image is assembled from independently built kernel/initramfs, distribution-signed shim/GRUB/MokManager packages, and two systemd Unified Kernel Images (UKIs). GRUB presents a normal Native UKI, a separate recovery UKI, an experimental UEFI OS-loader manager, and a direct-kernel diagnostic fallback. Each UKI embeds its kernel, initramfs, and fixed command line; signing the UKI covers those boot components together.

The default UKIs and SelectOS manager are unsigned. The optional signing helper signs both complete UKIs and the manager; the operator must enroll the signing certificate through the firmware's supported MOK/key process. SelectOS never disables Secure Boot or silently enrolls keys. The distro-signed first stage is recorded with package versions and checksums. The artifact manifest remains `PRODUCTION_READY=false`; QEMU/OVMF and physical UEFI tests remain required. See [the experimental build guide](docs/EXPERIMENTAL-NATIVE-IMAGE.md).

## Control Center

The LAN-only SelectOS Control Center is separate from boot and local OS selection. It now includes a token-authenticated Native one-time audit receiver and a Startup audits dashboard. The UEFI boot-time sender is still under implementation. The existing Linux heartbeat agent remains a separate legacy capability and is not part of the Native one-time audit flow. See [docs/CONTROL-CENTER.md](docs/CONTROL-CENTER.md).

## Runtime migration and release status

Read [docs/NO-LOGIN-MIGRATION.md](docs/NO-LOGIN-MIGRATION.md). A successful image build is not proof of firmware compatibility; each release requires artifact inspection, QEMU/OVMF integration tests, and physical UEFI testing.

## License

See [LICENSE](LICENSE). Kernel, GRUB, MokManager, and other third-party binaries retain their respective upstream licenses.
