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

- The Control Center now has a dedicated authenticated one-time audit receiver, PostgreSQL storage with `audit_id` deduplication, and an administrator-only Startup audits view.
- The old Linux heartbeat agent remains separate and is not part of this flow.
- The Native UEFI manager still needs the boot-time inventory collector and best-effort local-network HTTP sender. Until that is implemented, the receiver cannot yet receive audits from a real SelectOS boot.
- Existing UEFI `LoadImage` / `StartImage` logic remains the OS handoff mechanism; the audit must run before this call and must never prevent handoff if upload fails. Validate each part with automated tests before claiming it works.
