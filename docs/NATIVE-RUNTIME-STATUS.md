# SelectOS Native Runtime — Implementation Status

## Product context
SelectOS Native is intended to provide the PC's startup/selection and local management layer for PCs that may already have Windows, Linux, or multiple operating systems. It must preserve those installations, present an OS selector, and provide SelectOS-managed agentless monitoring/reporting to the SelectOS Control Center.

The current Native implementation is an experimental technical foundation, not the complete product.

## Experimental foundations in the repository
- Source-controlled Linux PID 1/initramfs built around BusyBox.
- Pinned Linux kernel source archive and tracked x86_64 configuration.
- Normal and recovery systemd Unified Kernel Images.
- Distribution-packaged shim/GRUB/MokManager staging.
- Experimental GNU-EFI OS-loader manager with a fixed allowlist and LoadImage/StartImage handoff.
- QEMU/OVMF tests for selected Native boot mechanics and a separate generic EFI child-app handoff.
- Build metadata, checksums, and reproducibility checks for selected build stages.

These are building blocks. They do not establish a safe installer, comprehensive OS discovery, production Windows/Linux boot support, or agentless runtime monitoring.

## Not implemented or not validated
1. **Non-destructive installer:** detect existing Windows/Linux installations, plan installation, preserve partitions and EFI entries, and support rollback.
2. **Complete OS discovery:** reliable detection across documented filesystems, encryption, partition, and bootloader combinations.
3. **Production OS selector and handoff:** reliably start actual Windows Boot Manager and supported Linux bootloaders on physical hardware.
4. **Agentless runtime observation:** retain a SelectOS-controlled monitoring mechanism after OS launch without installing an agent inside Windows/Linux. A conventional UEFI chainloader cannot do this by itself; an architecture decision and prototype are required.
5. **Comprehensive inventory and audit:** telemetry schema, hardware/firmware/storage/OS/runtime collection, privacy controls, local buffering, and event integrity.
6. **Control Center integration:** secure device identity, TLS reporting, schema validation, ingestion, dashboards, alerts, and retention aligned to the target telemetry.
7. **Recovery and upgrade lifecycle:** rollback, uninstall, update, and interrupted-install recovery.
8. **Broad hardware validation:** firmware vendors, Secure Boot configurations, storage controllers, graphics/input, and sleep/resume.

## Critical execution boundary
The UEFI manager executes before the operating system. Once it calls StartImage for another OS loader, it has handed off control. The Native Linux PID 1 only runs when the SelectOS Linux kernel itself is booted; it cannot continue running while Windows or another Linux kernel is in control.

Do not claim that the current boot manager collects live Windows/Linux processes, services, CPU usage, memory usage, or other runtime metrics. The no-agent monitoring requirement needs a separate, validated observation architecture.

## Required engineering decisions
- Select and document the agentless observation architecture, including threat model and compatibility constraints.
- Define supported install layouts and a non-destructive installer/rollback plan.
- Define OS discovery and handoff support matrix.
- Define telemetry schema, data minimization, local queue, and Control Center APIs.
- Establish end-to-end acceptance tests before expanding feature scope.

## Safety rules
- Discovery must be read-only.
- Never format, resize, repair, or write to existing OS partitions during discovery.
- Never overwrite an existing EFI loader or recovery partition.
- Never silently change BootOrder, Secure Boot state, or firmware keys.
- Never require Control Center, LAN, DNS, or internet for local boot/OS selection.
- Never describe the experimental image as production-ready.
