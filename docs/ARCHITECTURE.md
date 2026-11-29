# SelectOS Target Architecture

## Overview
The target architecture has three logical planes:
- **Startup and selection:** firmware launches SelectOS; SelectOS identifies the PC, discovers installed operating systems, and presents the selector.
- **Local monitoring:** SelectOS owns the mechanism that observes the machine and selected OS. No separate agent is to be installed inside Windows or Linux.
- **Central management:** SelectOS securely reports telemetry and audit events to the SelectOS Control Center.

Control Center is optional for local startup. A disconnected server must not prevent OS selection or use.

## Intended flow
```text
PC power-on
  -> BIOS / UEFI
  -> SelectOS startup environment
       identify hardware and firmware
       inspect disks and EFI partitions read-only
       discover supported OS boot entries
       show PC details and OS selector
  -> user selects an installed OS
  -> SelectOS-controlled OS launch / observation boundary
       start selected Windows / Linux OS
       retain validated SelectOS monitoring capability
       collect permitted runtime and health data
  -> local telemetry queue
  -> authenticated encrypted connection when available
  -> SelectOS Control Center
       inventory, monitoring, alerts, audit
```

The OS launch/observation boundary is a requirement still needing implementation. It is not a capability established by the current UEFI loader.

## Startup plane
### Firmware entry
- Use supported UEFI mechanisms.
- Change boot order only with explicit consent.
- Preserve vendor OS boot entries and recovery paths.
- Treat Secure Boot as a trust-chain requirement; never silently disable it or enroll keys.

### Hardware and OS discovery
- Begin with read-only discovery.
- Record device and partition identifiers, filesystem types, EFI loader paths, and detection confidence.
- Support a documented compatibility matrix.
- Treat encrypted, unreadable, unsupported, or ambiguous partitions as unknown.
- Never format, repair, resize, or write to an existing OS partition during discovery.
- Do not execute arbitrary EFI files found on disks.

### OS selection and handoff
- Show which installations were detected and which are supported.
- Preserve OS-specific boot parameters and bootloader behavior.
- A successful EFI child application return is not proof that Windows/Linux boots.
- Test actual Windows Boot Manager and supported Linux bootloaders on virtual and physical systems.

## Agentless monitoring: mandatory architecture decision
A conventional boot manager is a pre-OS program. When it starts Windows Boot Manager or a Linux bootloader, control transfers away. The boot manager does not keep running as a normal process inside the selected OS.

Therefore, simple chainloading cannot meet continuous runtime monitoring requirements by itself. The project must select and prove a mechanism that keeps SelectOS able to observe the selected OS without installing an agent inside it.

Candidate research areas:
- A SelectOS-controlled type-1 hypervisor or equivalent virtualization layer, with supported Windows/Linux installations running as managed guests.
- Hardware management and telemetry interfaces where available, recognizing that they do not expose every OS-level metric.
- Other platform-supported out-of-band observation methods that meet coverage and security requirements.

These are research candidates, not selected or implemented features. A hypervisor may require adapting existing installations, enabling virtualization, handling device passthrough, Secure Boot, disk encryption, sleep/resume, graphics, and performance. It must not be assumed that an existing bare-metal Windows installation can be transparently monitored by simply chainloading it.

Before building the installer, write an architecture decision record comparing feasibility, compatibility, security, performance, recoverability, and user impact. Do not silently introduce an in-OS agent if no viable no-agent approach has been proven.

## Local telemetry and offline behavior
- Collect only fields defined in the telemetry schema and enabled by policy.
- Store pending events in a bounded, integrity-protected local queue.
- Define retention, retry/backoff, duplicate handling, clock skew, and disk-full behavior.
- Never block boot or OS startup while waiting for Control Center.
- Do not place private keys or reusable server credentials on an unprotected EFI partition.
- Report unavailable metrics accurately; do not fabricate values.

## Control Center communication
- Use authenticated device identity and TLS with certificate validation.
- Separate enrollment credentials from ongoing per-device credentials.
- Support revocation and rotation.
- Validate schemas, sizes, timestamps, and authorization.
- Audit administrative access and configuration changes.
- Do not expose PostgreSQL directly to endpoints or the public internet.
- Remote shell, remote desktop, arbitrary remote command execution, and power actions are outside the approved scope.

## Installation and upgrade safety
The installer is a missing product component. It must inventory disks, partitions, filesystems, EFI entries, Secure Boot state, and installed OSes before proposing changes; show a human-readable plan; obtain explicit confirmation; preserve existing EFI files and NVRAM entries; verify integrity; provide rollback/uninstall/recovery; and survive interrupted installation without leaving the PC unbootable.

No installer is safe until destructive-operation tests, rollback tests, and physical Windows/Linux preservation tests pass.

## Trust boundaries
The design must account for firmware/Secure Boot, SelectOS startup/runtime, the selected OS and its kernel, local telemetry storage, network/API, and Control Center administrators. The threat model must address compromised OSes attempting to tamper with telemetry, impersonate devices, or access SelectOS secrets.

## Current status
The repository contains experimental UEFI/GRUB, Linux kernel/initramfs, UKI, and loader-handoff work, plus a separate Control Center prototype and Linux agent prototype. It does not yet implement the complete startup-to-agentless-monitoring-to-Control-Center architecture. See [NATIVE-RUNTIME-STATUS.md](NATIVE-RUNTIME-STATUS.md).
