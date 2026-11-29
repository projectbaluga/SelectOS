# SelectOS LAN API and Control Center Prototype

## Status and product context
This Go API/dashboard and PostgreSQL deployment is a prototype of the SelectOS central management plane. The target Control Center receives hardware, firmware, storage, installed-OS, runtime health, boot, and audit telemetry collected by SelectOS itself.

The repository's current Linux heartbeat agent runs inside an installed Linux OS and is not the target endpoint architecture. The final product requirement is agentless monitoring managed by SelectOS, without installing an agent inside Windows or Linux. The current server/API has not yet been integrated with that architecture or a comprehensive telemetry schema.

See [Product Vision](../../docs/PRODUCT-VISION.md), [Target Architecture](../../docs/ARCHITECTURE.md), and [Control Center](../../docs/CONTROL-CENTER.md).

## Prototype features
- PostgreSQL persistence, administrator accounts, and signed bearer tokens.
- Administrator dashboard at /dashboard.
- Server-host health metrics.
- Device enrollment using a bootstrap secret and per-device token.
- Linux heartbeat-agent prototype, basic inventory, and online/offline status.
- Application audit events and PostgreSQL backup/restore scripts.

These are prototype features, not evidence of full SelectOS endpoint monitoring.

## Deploy the prototype
On a Debian LAN server, install Docker Engine, Docker Compose, OpenSSL, and curl. From the repository root:

```sh
bash auth/server/setup.sh
```

The setup script preserves an existing environment file and database volume. Keep generated secrets private. The default API bind address is 127.0.0.1; use a TLS reverse proxy for LAN access. Never expose PostgreSQL directly to endpoints or the public internet.

Do not replace an existing .env with .env.example. Do not run docker compose down -v unless intentionally deleting the PostgreSQL volume.

## Prototype API
The current prototype includes health, administrator login/overview/device/event/backup endpoints and device enrollment/heartbeat endpoints. Consult the source and API tests for the exact contract.

## Not yet implemented
- Final SelectOS-managed agentless endpoint telemetry ingestion.
- Comprehensive, versioned PC/OS telemetry schema.
- Offline endpoint queue and replay protocol for the final Native runtime.
- Full device lifecycle, privacy/retention controls, and production hardening.
- End-to-end reporting from a physical PC running a selected existing OS without an in-OS agent.

The current Linux agent and API should be treated as development prototypes pending the architecture decision for agentless monitoring.
