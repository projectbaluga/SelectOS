# SelectOS Physical UEFI Validation Plan

This is a test plan, not evidence that physical machines have passed. The current Native image is experimental. Do not install it on a machine containing important data without a verified recovery route and disposable-disk test plan.

## Safety prerequisites
- Use a spare disk or disposable test machine for early testing.
- Keep original OS recovery media and vendor boot entries available.
- Record full disk and EFI layout before and after each test.
- Do not change Secure Boot, enroll keys, or alter BootOrder/BootNext without explicit test authorization.
- Record machine model, firmware vendor/version, CPU, storage controller, GPU, network devices, Secure Boot state, and artifact SHA-256.

## Test matrix
| Area | Required coverage | Pass evidence |
|---|---|---|
| Firmware | Multiple vendors and firmware revisions | SelectOS startup launches consistently |
| Storage | SATA, NVMe, USB storage | Devices and partition tables detected without writes |
| Existing Windows | Windows 11 on GPT/UEFI | Installation preserves Windows; Windows Boot Manager still starts |
| Existing Linux | Supported Linux distributions | Original bootloader and installation remain intact |
| Multi-OS | Windows + Linux, multiple Linux installs | Supported entries detected, selectable, and bootable |
| Secure Boot | Supported enrolled and default trust states | Documented chain validates; no silent bypass or enrollment |
| Recovery | Missing/corrupt SelectOS files, interrupted install | Original OS remains bootable; rollback succeeds |
| Runtime monitoring | Supported agentless observation architecture | SelectOS obtains documented metrics while selected OS runs, without an in-OS agent |
| Control Center | Connected and disconnected network | Secure reporting works; outage never blocks local boot/use |
| Power/lifecycle | Cold boot, warm reboot, sleep/resume where supported | No boot loops, data loss, or monitoring corruption |

## Required evidence record
For each machine, record test date, operator, hardware identifiers, firmware settings, partition/EFI snapshots, artifact digest, test case, expected and observed results, logs/photos, and whether every original OS still boots.

Use PASS only when observed behavior matches the expected result. Use FAIL or NOT RUN otherwise. A QEMU result is not a physical hardware result.

## Release gate
No production compatibility claim until non-destructive installation, rollback, existing OS preservation, multi-OS handoff, agentless runtime monitoring, and Control Center reporting have been validated on the advertised hardware/OS matrix.
