# SelectOS Documentation

This documentation distinguishes the intended SelectOS product from the current experimental implementation.

## Start here
- [Product Vision](PRODUCT-VISION.md): goals, user experience, scope, and success criteria.
- [Target Architecture](ARCHITECTURE.md): firmware startup, OS selection, agentless monitoring, offline behavior, and Control Center.
- [Native Runtime Status](NATIVE-RUNTIME-STATUS.md): implemented foundations and missing capabilities.
- [Control Center](CONTROL-CENTER.md): current prototype versus target responsibilities.

## Engineering and validation
- [Experimental Native Image](EXPERIMENTAL-NATIVE-IMAGE.md)
- [QEMU/OVMF Validation](QEMU-OVMF-UEFI-TEST.md)
- [Physical UEFI Validation Plan](PHYSICAL-UEFI-VALIDATION.md)
- [Secure Boot](SECURE-BOOT.md)
- [Legacy Runtime Migration Notes](NO-LOGIN-MIGRATION.md)

## Terminology
- **SelectOS startup environment:** the pre-OS environment launched by UEFI.
- **OS discovery:** read-only detection of installed operating systems and boot entries.
- **OS handoff:** starting the selected OS bootloader or EFI application.
- **Agentless monitoring:** SelectOS-managed observation without a separate agent inside the selected OS. This is a product requirement, not a current implemented capability.
- **Control Center:** optional central management plane for inventory, telemetry, alerts, and audit.

## Status language
Use Implemented only when code exists and has been tested for the stated behavior. Use Experimental when code exists but compatibility or reliability is incomplete. Use Planned for requirements without implementation. Use Not validated when adequate test evidence is absent.

A successful image build, QEMU test, or generic EFI handoff test is not proof of physical installation, Windows/Linux compatibility, or runtime monitoring.
