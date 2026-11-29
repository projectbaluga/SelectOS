# SelectOS Product Vision

## Product definition
SelectOS is a PC-level operating-system management, monitoring, and audit platform. It places a SelectOS-managed startup and management layer on a PC that may already contain Windows, Linux, or multiple operating systems. SelectOS identifies the PC, discovers supported installed operating systems, presents an OS selector, and starts the OS chosen by the user.

Existing operating systems are the workloads the PC owner wants to keep using. SelectOS is not intended to replace them with a new desktop OS. SelectOS is responsible for gathering and securely reporting PC and OS information to the SelectOS Control Center.

## Intended user experience
Example: a PC already has Windows 11 installed.
1. The user installs SelectOS using an installer that detects and protects the existing installation.
2. The PC powers on and BIOS/UEFI starts the SelectOS startup path.
3. SelectOS displays available pre-boot machine details and discovers supported installed operating systems.
4. If multiple OSes are present, SelectOS displays a selector.
5. The user chooses Windows 11, Ubuntu, or another supported OS.
6. SelectOS starts the selected OS without deleting or replacing it.
7. SelectOS provides the PC monitoring/audit mechanism without requiring a separate agent installed inside Windows or Linux.
8. SelectOS securely reports authorized information to the Control Center when a trusted network is available.

## Product principles
### Preserve the customer's machine
- Never silently erase, format, resize, or repurpose an existing OS partition.
- Inventory disk, partition, EFI, and boot configuration before proposing installation.
- Require informed consent for changes to partitions, EFI files, NVRAM entries, Secure Boot trust, or boot order.
- Provide tested rollback and recovery.

### SelectOS owns the management layer
- SelectOS is responsible for pre-boot identification, OS discovery, selection, monitoring, and audit.
- The target product must not depend on a separately installed Windows or Linux agent.
- The mechanism used to observe a running OS must be explicit, feasible, secure, and tested. A UEFI boot menu alone cannot provide live runtime telemetry after handing off to the OS.

### Local operation first
- A PC can start and use a selected supported OS when Control Center is unavailable.
- Network loss does not block the boot menu or OS selection.
- Local collection and bounded buffering continue where supported; synchronization resumes when connectivity returns.

### Central visibility with least privilege
- The Control Center receives inventory, health, configuration, and audit information according to a documented schema and policy.
- Collection is transparent, authenticated, encrypted in transit, access-controlled, and auditable.
- Device identity and credentials are protected against cloning and unauthorized reuse.

## Information categories
| Category | Examples |
|---|---|
| Device identity | SelectOS device ID, manufacturer, model, serial number where permitted |
| Firmware and boot | UEFI version, Secure Boot state, boot entries, boot outcome |
| Hardware inventory | CPU, RAM, motherboard, GPU, storage devices, network adapters |
| Storage | Disk model/capacity, partition map, filesystem types, free space, supported device health |
| Installed OS inventory | OS family/version, bootloader, partition association |
| Runtime health | CPU/memory pressure, uptime, temperatures, device health, OS availability |
| Configuration posture | Secure Boot, encryption status where safely observable, update posture where available |
| Audit events | Boot selection, boot failures, configuration changes, policy decisions, telemetry delivery |

This is a target telemetry scope, not a claim that every field is currently collected. Unknown or unavailable values must be reported as unknown. Passwords, tokens, document contents, browser history, keystrokes, and personal file contents are outside default inventory scope.

## Control Center responsibilities
- Register and identify managed PCs.
- Display hardware and installed-OS inventory.
- Display current and historical health telemetry where supported.
- Present boot outcomes, audit events, and alerts.
- Enforce role-based access, retention, export, and audit controls.
- Deliver administrative configuration only through explicitly designed, authenticated, narrowly scoped interfaces.

Control Center is not a boot dependency.

## Explicit non-goals unless separately approved
- Replacing Windows/Linux with a SelectOS desktop environment.
- Requiring an agent package installed inside each managed OS.
- Making cloud access mandatory.
- Remote shell, remote desktop, arbitrary command execution, or unattended destructive actions.
- Collecting user content or secrets by default.

## Critical technical feasibility gate
A UEFI application can inspect firmware-visible information and start another EFI application. Once it transfers control to Windows or Linux, it does not remain an ordinary running monitor. A separate SelectOS-controlled observation mechanism is required for live runtime monitoring without an in-OS agent.

Candidate research areas include a SelectOS-controlled type-1 hypervisor or supported hardware management facilities. These are options to investigate, not implemented features or a final architecture decision. They have compatibility, security, performance, installation, encryption, graphics, sleep/resume, and recovery implications. The project must compare and validate options before choosing one.

Do not claim runtime CPU usage, process/service inventory, live OS health, or continuous audit as implemented until the selected approach has end-to-end evidence.

## Definition of success
A release is aligned with this vision only when it can:
1. Install on a supported PC that already has Windows 11 without destroying it.
2. Preserve and recover the original OS boot path.
3. Discover and present supported OS installations, including multi-OS layouts.
4. Start each advertised OS reliably.
5. Provide SelectOS-managed monitoring without an in-OS agent.
6. Collect a documented, privacy-conscious set of PC and OS information.
7. Report securely to the Control Center.
8. Continue local startup and operation during network or Control Center outages.
9. Pass repeatable virtual and physical validation with recorded results.
