# SelectOS

Lightweight UEFI multi-boot selector transitioning from the bundled legacy Gate/Gbox runtime toward a native SelectOS runtime.

**Authentication decision:** central authentication is deferred. Boot and local OS selection must not depend on the Debian auth server, PostgreSQL, LAN, or internet access.

> **Legacy limitation:** the compatibility image still uses the prebuilt Gate/Gbox initramfs from `gate-test.img.gz`, including its old login/UI behavior. Its complete source and reproducible build recipe are not available, so that image is not the login-free release. See [the migration plan](docs/NO-LOGIN-MIGRATION.md).

## Native first milestone

The initial Native product scope is intentionally small: once per SelectOS startup, collect a basic PC/boot audit, send it to a locally deployed Control Center over the LAN, then continue to the selected existing OS. No in-OS agent, periodic heartbeat, continuous monitoring, hypervisor, cloud service, or internet dependency is part of this milestone. The audit must not block boot if the local Control Center is unavailable.

See [Native local one-time audit scope](docs/NATIVE-LOCAL-AUDIT-SCOPE.md) for the exact target and current implementation gaps.

## Boot components

| Component | Current state |
|---|---|
| UEFI / GRUB | Distribution-signed shim, GRUB and MokManager packages are staged independently for the Native image |
| Kernel | Pinned Linux 6.18.65 source archive and tracked x86_64 configuration |
| Native initramfs | Experimental BusyBox PID 1, deterministic archive and local recovery shell |
| UEFI selector | Experimental GNU-EFI app with fixed loader allowlist and LoadImage/StartImage handoff |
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
