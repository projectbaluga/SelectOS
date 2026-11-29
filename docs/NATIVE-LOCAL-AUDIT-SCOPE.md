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

This document defines the target scope; it does not claim the workflow is implemented. The current Native initramfs still has a diagnostic PID 1 flow, and its EFI discovery menu is read-only/diagnostic. The current Control Center documentation describes a separate Linux heartbeat agent; that agent is not the intended Native audit mechanism and must not be installed as part of this workflow.

The next implementation work should be limited to the one-time Native audit collector, a small authenticated Control Center audit-receive endpoint, and the boot handoff needed to continue into an existing OS. Validate each part with automated tests before claiming it works.
