# Legacy Runtime and Startup Migration Notes

## Product context
SelectOS is intended to be a PC management and OS-selection layer that preserves existing Windows/Linux installations. It is not intended to replace those installations. The startup experience must identify supported installed OSes, show a selector when appropriate, and launch the user's choice.

The product also requires SelectOS-managed monitoring without installing a separate agent inside each selected OS. That runtime monitoring requirement is separate from the boot selector and is not solved merely by removing a login prompt.

## Legacy image facts
The legacy compatibility image uses a prebuilt Gate/Gbox initramfs extracted from gate-test.img.gz. Its complete source and reproducible build recipe are not available in this repository. The image builder copies this binary; it cannot reliably change behavior embedded in it.

The legacy image is not the intended final SelectOS management architecture. Do not flash it expecting the new startup, monitoring, or Control Center workflow.

## Native migration direction
The Native implementation replaces the opaque legacy runtime with source-controlled components. The experimental Native image currently includes a Linux kernel/initramfs, GRUB menu, normal/recovery UKIs, and an experimental UEFI loader manager.

These are foundations only. They do not implement the complete non-destructive installer, comprehensive installed-OS discovery, production OS handoff, or agentless runtime monitoring.

## Target startup contract
1. UEFI starts the installed SelectOS startup path.
2. SelectOS performs read-only hardware, disk, partition, and installed-OS discovery.
3. SelectOS presents machine details and a selector for supported operating systems.
4. The user selects an OS.
5. SelectOS starts the selected OS using a supported, tested handoff mechanism.
6. Original OS partitions, bootloaders, recovery tools, and user data remain intact.
7. A separate agentless monitoring architecture provides approved runtime observations and reporting.

## Non-destructive installation requirements
- Inventory disks, partitions, filesystems, EFI boot entries, and Secure Boot state before proposing changes.
- Present a human-readable installation plan.
- Never format or resize an existing partition without explicit consent.
- Preserve original EFI loader files and NVRAM entries.
- Provide rollback, recovery media, and uninstall procedures.
- Test interruption and failure cases using disposable disks.

## Agentless monitoring boundary
A UEFI application or bootloader does not remain running after transferring control to Windows/Linux. The selected OS takes control of the machine. A separate SelectOS-controlled observation mechanism is required for live runtime monitoring without an in-OS agent. This is an open architecture and implementation requirement; the current Native initramfs or UEFI manager does not solve it.

## Acceptance criteria
- Existing Windows 11 remains bootable after SelectOS installation.
- Supported multi-OS configurations are detected and selectable.
- Unsupported layouts fail safely and are clearly identified.
- SelectOS launches each advertised OS on physical test hardware.
- Recovery and rollback preserve the original boot path.
- Agentless runtime observation is demonstrated without an in-OS agent.
- SelectOS securely reports documented telemetry to the Control Center.
- Local boot and OS use work when the Control Center and network are unavailable.
