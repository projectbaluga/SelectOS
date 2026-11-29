# Phase 2B corrective implementation gate

PR #40 was merged while explicitly marked WIP and while its body listed the core Phase 2B work as incomplete. The merge does not satisfy Phase 2B acceptance.

## Required acceptance criteria

1. **Inventory:** best-effort UEFI firmware vendor/revision, SMBIOS Type 0/1/2 identifiers from the system configuration table, and selected boot-entry label/path. Missing values must be represented honestly; JSON remains <=64 KiB.
2. **HTTP lifecycle:** locate HTTP Service Binding, create/configure a child, submit POST, receive response, enforce a bounded timeout, cancel outstanding tokens safely, destroy child, and close/free all events and buffers only after request quiescence.
3. **Fail-open integration:** invoke once per efi_main after a valid selection and immediately before LaunchEntry; every audit error must fall through to LaunchEntry. No NVRAM/disk writes.
4. **OVMF/QEMU tests:** actual UEFI-originated POST assertions for method/path/token header/body, plus no-network, unreachable/timeout, malformed-config cases proving selected child launch continues.
5. Full required GitHub Actions suite green.

No merge, no Phase 2C, until every criterion is implemented and the full CI suite passes.
