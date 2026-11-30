# SelectOS Native — Local One-Time Audit Scope

## Goal

For the first local-deployment milestone, SelectOS performs one simple audit each time the PC starts through SelectOS, sends that audit to the locally deployed SelectOS Control Center, and then continues to the selected existing operating system.

## Startup flow

1. The PC starts and enters the SelectOS boot path.
2. SelectOS collects a one-time snapshot of basic PC and boot information.
3. SelectOS attempts to send that snapshot to the Control Center on the local network.
4. SelectOS continues booting the selected existing Windows or Linux installation.

The audit must not become a boot dependency. If the Control Center is unavailable, SelectOS must not block the user from booting the existing OS. No internet or cloud service is required.

## Audit frequency and behavior

- One audit attempt per SelectOS startup.
- No periodic heartbeat.
- No background service or agent installed inside Windows or Linux.
- No continuous monitoring after the existing OS starts.
- No remote commands or remote control.

## Initial audit contents

Keep the first version small and useful:

- Stable SelectOS device identifier.
- Audit timestamp.
- PC manufacturer and model, when available.
- Firmware vendor/version and boot mode, when available.
- CPU model and logical processor count.
- Installed memory total.
- Detected disks and partitions (device, size, filesystem/type when available).
- Discovered supported OS boot entries and their loader paths.
- SelectOS build/version.

Do not collect user files, passwords, browsing data, or unrelated personal information.

## Local deployment

The Control Center is deployed locally and receives audit snapshots over the private LAN. No cloud account or internet connection is required. The Native PC must remain bootable when the Control Center is powered off or unreachable.

The first implementation may simply attempt one local upload and continue booting if it fails. Persistent offline queuing is not required for this milestone unless separately requested.

## Existing operating systems

SelectOS must discover and launch existing OS bootloaders without reinstalling, replacing, formatting, or modifying their partitions. The audit scan is read-only. Any future installer or disk-layout changes require a separate, explicit design and safety review.

## Explicitly out of scope

- Windows/Linux agents.
- Hypervisor or virtual-machine conversion.
- Continuous or in-OS monitoring.
- Periodic heartbeat and per-PC live metrics.
- Remote shell, desktop, restart, or shutdown.
- Cloud services or internet dependency.
- Advanced historical analytics.

## Implementation status

- The Control Center has a dedicated token-authenticated one-time audit receiver, PostgreSQL storage with `audit_id` deduplication, and an administrator-only Startup audits view.
- The Native UEFI manager now performs one audit attempt on the first valid OS selection in each manager invocation, immediately before `LoadImage` / `StartImage`.
- The boot-time collector reports the UEFI system-table firmware vendor/revision, SMBIOS Type 0/1/2 identifiers when present, the selected boot-entry label/path, device ID and collection timestamp. Missing SMBIOS values are emitted as empty strings. The JSON body is capped at 64 KiB.
- The sender reads its settings from the read-only ESP file `\EFI\SelectOS\native-audit.conf`. The file contains `url=http://IPv4[:port]/v1/native/audits`, `device_id=...`, and `token=...` lines. The URL is restricted to the existing local IPv4 HTTP endpoint; this initial UEFI client does not provide TLS, so deploy it only on a trusted isolated LAN or behind a network boundary that protects the token.
- The HTTP client starts the NIC drivers, obtains a transient DHCPv4 lease through a DHCP Service Binding child on the HTTP controller, then creates/configures the HTTP Service Binding child and sends POST with `X-SelectOS-Audit-Token`. DHCP uses bounded synchronous Start with two one-second discovery attempts and two one-second request attempts; HTTP request and response waits are each five seconds, with cancellation and a 1.5-second quiescence grace period. The client stops/destroys the HTTP child before releasing DHCP, and only frees request storage after token quiescence. If firmware does not confirm cancellation or child shutdown, the client intentionally retains the in-flight context rather than freeing memory still owned by firmware.
- Missing/malformed configuration, missing network services, connection errors, rejected responses, and timeouts are fail-open. The sender performs no NVRAM writes and does not write to the ESP or other disks. The legacy Linux heartbeat agent remains separate and is not part of this flow.
- OVMF/QEMU coverage now includes an actual POST contract check and no-network, unreachable-server, delayed-response/timeout, and malformed-config handoff cases. Run `python3 tests/test-qemu-ovmf-audit.py`; the full image and manager handoff tests remain separate checks.
