# SelectOS Native Secure Boot

Secure Boot is a chain-of-trust property, not a single successful signing
command. The Native image uses distribution-signed shim/GRUB/MokManager
packages for its first stage and systemd Unified Kernel Images (UKIs) for the
Native runtime and recovery paths.

## Boot trust chain

1. UEFI firmware validates the distribution-signed shim.
2. Shim validates the distribution-signed GRUB using its vendor trust.
3. GRUB validates the selected UKI through the shim lock protocol.
4. The UKI signature covers its embedded Linux kernel, initramfs and fixed
   kernel command line. Normal and recovery are separate UKIs, so the recovery
   command line is covered by its own signature.

The UKI format combines the kernel, initramfs and command line into one EFI
PE image. See the upstream [ukify documentation](https://www.freedesktop.org/software/systemd/man/latest/ukify.html)
and [systemd-stub documentation](https://www.freedesktop.org/software/systemd/man/latest/systemd-stub.html).

## Build and sign

Install the build dependencies described in
[EXPERIMENTAL-NATIVE-IMAGE.md](EXPERIMENTAL-NATIVE-IMAGE.md), then build the
Native kernel, initramfs, UKIs and EFI manager. Keep the private key outside
the repository and image:

```sh
SELECTOS_SECURE_BOOT_KEY=/secure/offline/selectos.key \
SELECTOS_SECURE_BOOT_CERT=/secure/offline/selectos.crt \
  bash scripts/sign-native-efi.sh

sudo SELECTOS_BUILD_NATIVE_EXPERIMENTAL=1 \
SELECTOS_USE_SIGNED_ARTIFACTS=1 \
  bash scripts/build-native-image.sh
```

The signing helper creates and verifies signed copies of:
- `selectos.efi` (experimental OS-loader manager)
- `selectos-native.efi` (normal Native UKI)
- `selectos-recovery.efi` (recovery UKI)
- `vmlinuz` (retained as a separately signed diagnostic artifact)

The image packager uses the signed UKIs and signed manager when
`SELECTOS_USE_SIGNED_ARTIFACTS=1`. It does not replace unsigned build outputs.

## Key enrollment and custody

- Use a dedicated signing certificate and protect the private key offline or
  with a hardware-backed service.
- Convert the public certificate to DER and request shim MOK enrollment using the platform's documented process, for example `openssl x509 -in selectos.crt -outform DER -out selectos.der` followed by `sudo mokutil --import selectos.der`. Complete the confirmation in MokManager at the next boot before expecting the custom UKIs to boot.
- If the platform uses a different owner-key workflow, follow its vendor documentation instead; never assume that a certificate is trusted merely because `sbverify` accepts it.
- Do not automate enrollment, change `BootOrder`/`BootNext`, disable Secure
  Boot, or alter firmware variables from SelectOS.
- Never put private keys, passphrases, or enrollment secrets in Git, CI logs,
  repository artifacts, or ordinary CI variables.
- Define revocation, rotation, backup and signing-access procedures before
  any production rollout.

## What is and is not proven

The build verifies each signed artifact against the supplied certificate and
records checksums. The distribution package versions and hashes of shim, GRUB
and MokManager are recorded separately.

This does not prove that a target machine trusts the certificate, that its
MOK database is correctly enrolled, or that its firmware accepts the complete
chain. QEMU with Secure Boot disabled validates boot mechanics, not Secure
Boot policy. A separate Secure-Boot-enabled OVMF run and physical firmware
tests with the actual enrolled key are release gates.

The optional UEFI OS-loader manager also launches other OS loaders. Firmware
and shim/GRUB signature policy remains in force; SelectOS does not bypass it.
The artifact remains `PRODUCTION_READY=false` until the trust chain and
physical hardware matrix are validated.
