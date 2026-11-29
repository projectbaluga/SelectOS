# SelectOS

SelectOS is intended to be a **PC-level operating-system management, monitoring, and audit platform**. It places a SelectOS-managed startup layer on a PC that may already contain Windows, Linux, or multiple operating systems. SelectOS identifies the machine, discovers supported installed operating systems, presents an OS selector, starts the user's choice, and provides the management mechanism that reports PC information to the SelectOS Control Center.

SelectOS is **not intended to replace Windows, Linux, or other installed operating systems**. Existing installations and user data must be preserved.

> **Status:** This is the product direction, not a claim that the complete workflow is implemented. The repository currently contains experimental UEFI/Linux boot components and a separate prototype Control Center/API. A safe installer, reliable installed-OS discovery and handoff, and SelectOS-managed agentless runtime monitoring are not yet demonstrated end to end.

## Intended user flow

1. PC powers on and runs BIOS/UEFI.
2. Firmware starts the SelectOS boot path.
3. SelectOS identifies the PC and discovers supported installed operating systems.
4. SelectOS displays available pre-boot PC details and an OS selector when multiple systems are present.
5. The user selects Windows, Linux, or another supported OS.
6. SelectOS starts the selected OS without deleting or replacing the existing installation.
7. SelectOS provides the PC monitoring and audit mechanism and securely reports available information to the Control Center.
8. If the network or Control Center is unavailable, local startup and OS use continue.

## Core requirements

- Preserve existing operating systems, partitions, recovery environments, and boot entries.
- Provide a non-destructive installer with explicit consent, verification, and rollback.
- Own the startup experience and discover supported multi-OS configurations.
- Provide monitoring managed by SelectOS itself; do not require a separate agent installed inside Windows or Linux.
- Collect a documented, privacy-conscious inventory of hardware, firmware, storage, installed OSes, health, and audit events.
- Report securely to the Control Center when connected.
- Keep local boot and OS selection independent of Control Center, LAN, DNS, and internet.
- Fail safely and preserve a recovery route.

## Current implementation status

| Area | Current state |
|---|---|
| UEFI/GRUB boot foundation | Experimental |
| Linux kernel and Native initramfs | Experimental x86_64 build |
| Normal and recovery UKIs | Build pipeline exists; validation remains limited |
| UEFI loader handoff | Experimental allowlisted manager; not proof of production Windows/Linux compatibility |
| Complete installed-OS discovery | Incomplete |
| Existing-OS-preserving installer | Not implemented |
| SelectOS-managed agentless runtime monitoring | Not implemented |
| Control Center | Separate prototype Go API/dashboard and Linux heartbeat-agent prototype |
| End-to-end PC-to-Control-Center flow | Not implemented or validated |

The current Linux agent is a prototype and is **not the target endpoint architecture**. The product requirement is that SelectOS itself provides monitoring without an agent installed inside each managed OS.

## Important technical boundary

A conventional UEFI boot manager runs before the selected operating system. When it chainloads Windows or Linux, firmware boot services end and the selected OS takes control. The boot manager does not automatically remain running and cannot, by itself, inspect live processes, services, memory use, or runtime state.

Therefore, agentless monitoring after OS handoff is a core architecture problem that must be solved and proven. It requires a SelectOS-controlled observation mechanism that remains below or alongside the selected OS, or another technically validated approach. A UEFI boot menu alone cannot provide continuous runtime monitoring. Installing an agent inside each OS is not the intended solution.

## Documentation

- [Product Vision](docs/PRODUCT-VISION.md)
- [Target Architecture](docs/ARCHITECTURE.md)
- [Documentation Index](docs/README.md)
- [Native Runtime Status](docs/NATIVE-RUNTIME-STATUS.md)
- [Experimental Native Image Build](docs/EXPERIMENTAL-NATIVE-IMAGE.md)
- [Control Center](docs/CONTROL-CENTER.md)
- [Physical UEFI Validation Plan](docs/PHYSICAL-UEFI-VALIDATION.md)
- [QEMU/OVMF Tests](docs/QEMU-OVMF-UEFI-TEST.md)

## Development policy

Do not claim production readiness from an image build or generic EFI child-app test. Test with disposable disks first. Never change partitions, EFI files, firmware keys, or boot order without explicit consent. Do not make Control Center availability a prerequisite for local boot. Do not add remote shell, remote desktop, arbitrary remote commands, or power actions as implicit features.

## License

See LICENSE. Kernel, GRUB, MokManager, and other third-party binaries retain their respective upstream licenses.
