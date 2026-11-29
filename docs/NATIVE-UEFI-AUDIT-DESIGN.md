# Native UEFI one-time audit sender — implementation contract

## Scope and boot-order invariant

The sender belongs to the UEFI boot manager, not the Linux PID 1 recovery runtime and not the legacy in-OS agent. It performs at most one opt-in audit attempt during a single `efi_main` execution. The attempt is made after the user enters a valid selection and immediately before `LaunchEntry()`. It is deliberately outside `LaunchEntry()`, so a child loader returning to the menu cannot cause a second attempt.

The sender is strictly best-effort. Its public entry point must return to the caller for every condition, including missing or invalid configuration, absent HTTP Service Binding, unsupported firmware networking, DHCP failure, request/response error, timeout, cancellation error, and resource exhaustion. The caller must invoke `LaunchEntry()` unconditionally after the sender returns. No network error may alter the selected entry or return path.

## Configuration contract

Opt-in file on the manager's own ESP:

`EFI/SelectOS/audit.conf`

UTF-8/ASCII line format, one key per line:

```ini
url=http://192.168.1.20:8080/v1/native/audits
device_id=selectos-lab-001
token=replace-with-a-random-32-byte-or-longer-secret
```

Rules:
- All three keys are required; duplicates, unknown keys, control characters, overlong lines, missing values, and malformed values reject the entire config.
- URL must use literal IPv4 (no DNS), explicit or default HTTP port, and the exact `/v1/native/audits` path. HTTPS is not accepted by this initial firmware implementation.
- Device ID must satisfy the receiver's device-ID validator; token must be at least 32 printable ASCII bytes.
- Config read is read-only. The sender must not write files, EFI variables, boot variables, or disk metadata.
- No config means no attempt to initialize networking.

**Security warning:** this first transport is plain HTTP. The audit token and hardware inventory are visible to devices able to observe or intercept the local network. Use only on a trusted, isolated LAN. Do not expose the receiver port to untrusted networks. TLS is not implied or provided by this design.

## UEFI HTTP lifecycle

Use the UEFI HTTP Service Binding and HTTP protocols:
1. Locate handles publishing `EFI_HTTP_SERVICE_BINDING_PROTOCOL`.
2. Create one HTTP child and open `EFI_HTTP_PROTOCOL` on that child.
3. Configure IPv4 with DHCP/default address and a bounded HTTP timeout. The URL contains a numeric IPv4 destination, so no DNS service is needed.
4. Create request and response events/tokens at a permitted TPL. Keep request headers, URL, body, message structures, tokens, and events alive until each operation has completed or has been cancelled and quiesced.
5. Submit POST with `Content-Type: application/json`, `X-SelectOS-Audit-Token`, and the exact path.
6. Poll the HTTP instance while checking completion events against a single monotonic deadline. Never wait indefinitely or use a firmware wait that can block forever.
7. On timeout, call HTTP Cancel for the outstanding token, then reset the HTTP instance with Configure(NULL) where supported before releasing token-owned buffers/events.
8. Close the HTTP protocol, destroy every successfully created child exactly once, and free all allocated pools on every exit path.

All firmware calls that may fail are checked. Cleanup errors are logged only to the debug console and never replace the original fail-open result. The implementation must not call `SetVariable`, `GetVariable`, `ExitBootServices`, or any disk write operation.

## Payload

POST JSON accepted by `auth/server/native_audit.go`:
- `device_id`
- `audit_id` (8–80 ASCII alphanumeric/dot/underscore/hyphen)
- `collected_at` (UTC RFC3339)
- `manufacturer`, `model`
- `firmware_vendor`, `firmware_version`, `boot_mode`
- `cpu_model`, `cpu_cores`, `memory_bytes`
- `selectos_version`
- `disks` (array)
- `boot_entries` (array)

The encoded body must be no larger than 64 KiB. JSON strings must be escaped; no raw firmware strings may be concatenated without escaping. The boot-entry list is the already-discovered read-only allowlisted list. Missing hardware inventory fields are represented as empty strings or zero values, never guessed.

## Required CI coverage before Phase 2B can pass

- Config parser tests: absent, valid, duplicate, unknown, malformed IPv4, wrong path/scheme, bad token, invalid device ID, overlong line/file, and control characters.
- JSON encoder tests: escaping, exact receiver field names, valid empty arrays, maximum-size enforcement, and audit-ID validation.
- Static/source invariants: one call site per `efi_main` run, positioned after valid selection and immediately before `LaunchEntry()`; sender cannot call LaunchEntry or loop; forbidden EFI variable/ExitBootServices calls remain absent.
- Resource lifecycle tests: every successful CreateChild matched by exactly one DestroyChild; every created event closed; outstanding tokens cancelled on timeout; buffers freed only after completion/cancellation.
- Mock receiver integration: QEMU firmware sends the exact POST path, token header, and valid JSON to a host-side local mock endpoint; verify one request only even when the child returns.
- No-network QEMU integration: boot with audit config enabled but networking absent; verify the child marker still appears within the test deadline and no firmware wait hangs.
- Existing QEMU child-loader handoff test remains green with audit config absent.

The sender must not be described as end-to-end validated until the mock receiver observes a real UEFI-originated request in CI. Physical firmware compatibility and Secure Boot validation remain separate hardware gates.
