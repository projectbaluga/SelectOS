# SelectOS Native physical UEFI validation

This checklist is a test plan, not evidence that physical machines have passed.
Do not replace the current working boot path until each target machine has a
verified recovery route and its test results are recorded.

## Safety prerequisites

- Use a spare disk or a disposable USB drive; never test against a disk with
  the only copy of important data.
- Keep the vendor OS boot entry and recovery media available.
- Start with Secure Boot disabled only when explicitly testing the unsigned
  development build; never change a user's firmware setting without consent.
- Do not write BootOrder/BootNext or enroll/delete firmware keys during basic
  compatibility testing.
- Record machine model, firmware vendor/version, CPU architecture, storage
  controller, GPU, USB controller, Secure Boot state, and image SHA-256.

## Minimum hardware matrix

| Class | Required coverage | Pass evidence |
|---|---|---|
| UEFI firmware | At least two vendors and both current and older firmware revisions | EFI application starts, keyboard input works, no firmware hang |
| Storage | SATA AHCI, NVMe, USB mass storage | Kernel sees device and GPT ESP; read-only scan mounts/unmounts ESP |
| Filesystems | FAT32 ESP, ext4 root/data where used | No writes during discovery; unsupported filesystems fail clearly |
| Boot handoff | One supported Windows loader and one supported Linux loader | Child loader starts and expected OS reaches its own boot stage |
| Recovery | Missing/corrupt kernel, missing initramfs, no ESP, unreadable loader | Clear diagnostic and usable recovery console; original boot entry remains |
| Input/display | USB keyboard, built-in keyboard where applicable, basic console/GOP | Menu is visible and input is responsive |
| Power/failure | Child loader returns or fails; removable media removed | Menu/recovery returns without leaked handles or reboot loop |

## Per-machine record

Record date, operator, hardware identifiers, firmware settings, image digest,
test case, expected result, observed result, serial/photo evidence, and whether
the original OS still boots. A test is PASS only when the observed behavior
matches the expected result. Use NOT RUN rather than inferring success from
QEMU.

## Release gate

No production claim until all supported hardware classes pass, recovery has
been demonstrated, and the signed boot chain is verified with Secure Boot
enabled on machines whose firmware trusts the selected certificate.
