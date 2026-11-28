#!/usr/bin/env bash
set -Eeuo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${SELECTOS_NATIVE_OUT:-$ROOT/dist/native}"
KEY="${SELECTOS_SECURE_BOOT_KEY:-}"
CERT="${SELECTOS_SECURE_BOOT_CERT:-}"
[[ -n "$KEY" && -n "$CERT" ]] || {
  echo "ERROR: Set SELECTOS_SECURE_BOOT_KEY and SELECTOS_SECURE_BOOT_CERT. Never commit private keys." >&2
  exit 1
}
[[ -r "$KEY" && -r "$CERT" ]] || { echo "ERROR: Signing key or certificate is not readable." >&2; exit 1; }
command -v sbsign >/dev/null 2>&1 || { echo "ERROR: Install sbsigntool (sbsign)." >&2; exit 1; }
command -v sbverify >/dev/null 2>&1 || { echo "ERROR: Install sbsigntool (sbverify)." >&2; exit 1; }
[[ -s "$OUT/selectos.efi" && -s "$OUT/vmlinuz" && -s "$OUT/selectos-native.efi" && -s "$OUT/selectos-recovery.efi" ]] || {
  echo "ERROR: Build selectos.efi and vmlinuz before signing." >&2
  exit 1
}
umask 077
TEMP_FILES=()
SIGNED_OUTPUTS=()
SUCCESS=false
cleanup() {
  for path in "${TEMP_FILES[@]}"; do rm -f -- "$path"; done
  if [[ "$SUCCESS" != "true" ]]; then
    for path in "${SIGNED_OUTPUTS[@]}"; do rm -f -- "$path"; done
  fi
}
trap cleanup EXIT
for name in selectos.efi vmlinuz selectos-native.efi selectos-recovery.efi; do
  source="$OUT/$name"
  temporary="$OUT/$name.signed.tmp"
  signed="$OUT/$name.signed"
  TEMP_FILES+=("$temporary")
  [[ ! -e "$signed" ]] || { echo "ERROR: Refusing to overwrite $signed" >&2; exit 1; }
  sbsign --key "$KEY" --cert "$CERT" --output "$temporary" "$source"
  sbverify --cert "$CERT" "$temporary"
  mv -- "$temporary" "$signed"
  SIGNED_OUTPUTS+=("$signed")
done
cat > "$OUT/SECURE-BOOT-SIGNING-INFO.txt" <<INFO
SELECTOS_EFI_APP_SIGNED=true
SELECTOS_KERNEL_SIGNED=true
SELECTOS_NATIVE_UKI_SIGNED=true
SELECTOS_RECOVERY_UKI_SIGNED=true
SIGNING_METHOD=sbsign
CERTIFICATE_FILE=$(basename "$CERT")
PRIVATE_KEY_STORED_IN_REPOSITORY=false
TRUST_ENROLLMENT_VERIFIED=false
FIRMWARE_SECURE_BOOT_BOOT_VERIFIED=false
WARNING=The platform trust chain, shim/GRUB signatures, certificate enrollment, and physical firmware boot still require independent verification.
INFO
(
  cd "$OUT"
  sha256sum selectos.efi.signed vmlinuz.signed selectos-native.efi.signed selectos-recovery.efi.signed SECURE-BOOT-SIGNING-INFO.txt > SECURE-BOOT-SHA256SUMS
)
SUCCESS=true
echo "Signed copies verified against the supplied certificate."
echo "These signatures alone do not establish a complete Secure Boot trust chain."
