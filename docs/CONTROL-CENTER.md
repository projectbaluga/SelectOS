# SelectOS Control Center

## Purpose
The SelectOS Control Center is the central management plane for SelectOS-managed PCs. Its target role is to receive hardware, firmware, storage, installed-OS, runtime health, boot, and audit telemetry collected by SelectOS itself.

The Control Center is optional for local startup. A PC must be able to discover and select a supported installed OS when the Control Center, LAN, DNS, or internet is unavailable.

## Target responsibilities
- Device enrollment and lifecycle management.
- Hardware, firmware, storage, and installed-OS inventory.
- Current and historical health telemetry where supported.
- Boot selection, boot outcome, and diagnostic audit events.
- Alerts for device health, policy drift, and reporting failures.
- Role-based administrator access, retention, export, and audit controls.
- Secure configuration delivery only through explicitly designed, narrowly scoped interfaces.

Unknown, unsupported, stale, and unavailable values must be represented accurately.

## Current repository implementation
The repository contains a Go API/dashboard and PostgreSQL deployment plus a Linux systemd heartbeat-agent prototype. The prototype includes administrator authentication, device enrollment/credential revocation, heartbeat reporting, basic host metrics, application audit events, and backup/restore scripts.

This is **not yet the target SelectOS architecture**:
- The Linux agent runs inside an installed Linux OS and conflicts with the final no-in-OS-agent requirement.
- It reports limited host information, not comprehensive PC/OS auditing.
- A Windows agent is not implemented.
- The API/dashboard is not integrated with Native boot-time identity, a local telemetry queue, or an agentless observation mechanism.
- No end-to-end agentless telemetry pipeline has been demonstrated.

Treat the agent and current enrollment/heartbeat API as prototype/reference work pending redesign.

## Architecture and security requirements
- Secure device identity and enrollment lifecycle.
- TLS with certificate validation.
- Distinct, revocable, rotatable enrollment and device credentials.
- Versioned, minimized telemetry schemas.
- Server-side schema validation, authorization, retention, and audit.
- Least-privilege administrator access.
- PostgreSQL must not be exposed directly to endpoint PCs or the public internet.
- Control Center outage must not block local startup or OS use.

Remote shell, remote desktop, arbitrary remote command execution, and remote restart/shutdown are not part of the approved scope.

## Existing prototype deployment
The current server is designed for a Debian LAN host using Docker Compose and PostgreSQL. The default API bind address is 127.0.0.1; use a TLS reverse proxy for LAN access. Keep secrets in the private server environment file. Never replace an existing database environment file with a template or delete the PostgreSQL volume during an update.

See [auth/server/README.md](../auth/server/README.md) for prototype-specific deployment instructions.

## Validation still required
- Define the final SelectOS-to-Control-Center telemetry contract.
- Implement authenticated ingestion from the SelectOS-managed monitoring plane.
- Validate offline buffering, replay, deduplication, and credential revocation.
- Test multi-PC enrollment and isolation.
- Add privacy, retention, export, and access-control tests.
- Demonstrate a complete physical-PC-to-Control-Center flow without an agent installed inside the selected OS.
