# SelectOS Native Secure Boot

Secure Boot must be implemented as a complete trust chain, not as a successful
signature command on one EFI binary. SelectOS must never disable firmware
verification, bypass image authentication, or silently enroll keys.

## Current signing helper

Build the unsigned native EFI application and kernel first, then sign copies
using an operator-controlled key and certificate:

```sh
sudo apt-get install -y sbsigntool
SELECTOS_SECURE_BOOT_KEY=/secure/offline/selectos.key \
SELECTOS_SECURE_BOOT_CERT=/secure/offline/selectos.crt \
  bash scripts/sign-native-efi.sh
```

The helper signs `dist/native/selectos.efi` and `dist/native/vmlinuz` into
separate `.signed` files, verifies each with `sbverify`, and records
checksums. It does not overwrite the unsigned originals or copy private keys
into the image/repository.

## Key custody

- Generate and protect the production key outside the source repository.
- Prefer offline or hardware-backed custody for the private key.
- Restrict signing access, record key identifiers, rotate/revoke keys through
  a documented process, and protect backups.
- Never put private keys, passphrases, or enrollment secrets in GitHub Actions
  logs, repository files, artifacts, or ordinary repository secrets.
- A CI signing job may be added only after a hardware-backed signing service
  and access policy are chosen.

## Trust-chain limitations

Signing `selectos.efi` and the Linux EFI-stub kernel does not sign or validate
the first-stage shim/GRUB binaries extracted from the compatibility image.
A complete deployment must establish that firmware trusts the first-stage
loader, that shim trusts the next-stage GRUB (or that firmware directly trusts
it), and that GRUB's policy accepts the signed kernel and next-stage EFI
application. Certificate enrollment/MOK behavior is machine-specific and is
not automated by SelectOS.

No firmware key enrollment, MOK enrollment, BootOrder/BootNext update, or
Secure Boot bypass is implemented. The current build remains
`PRODUCTION_READY=false`; signed artifacts are not proof of a successful
Secure Boot boot.
