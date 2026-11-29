# SelectOS-to-Control-Center Integration

## Target model
SelectOS itself is responsible for collecting and reporting information about the managed PC. The intended product does not require a separate agent installed inside Windows or Linux.

The Control Center is an optional central management plane. It must not be a prerequisite for firmware startup, local OS discovery, OS selection, or use of the selected OS.

## Current implementation warning
The repository's current auth/agent is a Linux systemd service that runs inside an installed Linux distribution. It sends a basic heartbeat and host metrics. It is a prototype/reference implementation only and is **not the target no-agent architecture**. It does not satisfy SelectOS-managed monitoring across Windows/Linux installations.

For current prototype setup details, see [auth/agent/README.md](../auth/agent/README.md) and [Control Center](CONTROL-CENTER.md).

## Required integration design
- SelectOS-managed device identity and secure enrollment lifecycle.
- TLS with certificate validation and revocable per-device credentials.
- Versioned telemetry schema for hardware, firmware, storage, installed OSes, runtime health, boot outcomes, and audit events.
- Local buffering with bounded storage, retry/backoff, deduplication, and recovery after network outages.
- Server-side schema validation, authorization, retention, audit, and alerting.
- Clear representation of unsupported or unavailable metrics.

## Offline contract
When the Control Center is unreachable, the PC must still start, the OS selector must still work, and the selected OS must remain usable. Local collection must not block startup. Pending telemetry may be buffered within defined limits and transmitted when connectivity returns.

## Security requirements
- Do not store private keys or reusable enrollment secrets on an unprotected EFI System Partition.
- Authenticate every device and validate the server certificate.
- Protect local telemetry against tampering to the extent supported by the selected architecture.
- Minimize sensitive information and document exactly what is collected.
- Do not add remote shell, arbitrary command execution, or power-control capabilities by implication.
