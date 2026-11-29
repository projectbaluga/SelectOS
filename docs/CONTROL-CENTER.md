# SelectOS Control Center

The Control Center is an administrator-only web console for the Debian server on the local network. It is separate from the SelectOS PC boot/login path: a PC boots and selects an OS without this server, without internet, and without the dashboard.

## Implemented in this milestone

- Responsive web dashboard at /dashboard, served by the Go API (no external JavaScript/CDN dependency).
- Existing server administrator login; administrator role is checked by every protected API request.
- Server overview: hostname, OS/architecture, CPU core count, uptime, load average, memory, root filesystem use, database health, and registered/online device counts.
- Device enrollment with a shared bootstrap secret and unique per-device random bearer credential. Only a SHA-256 hash of the device credential is stored server-side.
- Linux device heartbeat agent, 30-second reporting interval, host/IP/platform/version and memory/disk metrics.
- Device inventory and revoke action. Revocation invalidates the credential; a device must enroll again to report.
- Recent application audit events.
- Native one-time audit receiver: a dedicated token-authenticated endpoint stores boot snapshots once per `audit_id`; administrators can review the latest 200 snapshots in the Startup audits dashboard.
- Backup inventory and host-side PostgreSQL backup/restore scripts. Restore requires an explicit typed confirmation.
- Browser security headers and same-origin static assets.

## Not included / intentionally deferred

- No PC user login, boot gate, remote desktop, remote shell, file browsing, restart, or shutdown.
- No remote command channel. This prevents a dashboard compromise from becoming a fleet-wide arbitrary command execution path.
- No internet/cloud dependency. The dashboard and API are intended for the private LAN.
- The current agent reports memory and disk utilization; CPU, memory and disk metrics are reported by the Linux agent. Per-PC historical graphs are not implemented.
- Audit events are application events, not a full journalctl/syslog viewer.
- Dashboard administrator authentication is management-plane access; it does not authenticate a person at a SelectOS workstation.

## Deploy the server (one command)

1. On Debian, install Docker Engine, the Docker Compose plugin, OpenSSL, and curl.
2. From the repository root, run:

       bash auth/server/setup.sh

The script handles new installs and updates. For a new installation, it generates independent secrets, creates a private mode-0600 `.env`, and prints the initial administrator password once; save it securely. For an existing installation, it preserves the current `.env`, starts PostgreSQL, creates a compressed backup, and only then rebuilds/updates the API. It refuses to invent new database credentials if an existing PostgreSQL volume is present but the original `.env` is missing or still contains template placeholders.

The script checks the API health endpoint before reporting success. It does not delete Docker volumes. Never run `docker compose down -v` unless you intentionally want to delete the PostgreSQL data.

The default `SELECTOS_BIND_IP` is `127.0.0.1`, intended for a TLS reverse proxy. A sample Caddy configuration is provided in `auth/server/deploy/Caddyfile`. Use a private DNS name and install/trust the private CA certificate on the administrator browser and endpoint PCs. Do not expose port 8088 directly to untrusted networks.

For a small isolated test LAN only, `SELECTOS_BIND_IP` may be set to the Debian server's LAN IP and the dashboard opened at `http://SERVER-LAN-IP:8088/dashboard/`. HTTP exposes credentials and bearer tokens to anyone able to observe the LAN; do not use this mode on shared/untrusted networks.

## Legacy Linux heartbeat agent (not part of Native audit)

> **Important:** This is an older, optional Linux-only agent workflow. Do not install it as part of SelectOS Native. The Native milestone performs one audit during SelectOS startup and sends it directly to the local Control Center; it does not install an agent in Windows or Linux and does not send periodic heartbeats. The Native audit receiver and UEFI boot-time sender are implemented. Native startup snapshots appear in Startup audits when a valid ESP sender config is present and the Control Center is reachable; audit failure never blocks the selected OS.


1. Install Go 1.23+ on a build machine, then build auth/agent:

       cd auth/agent
       go build -trimpath -o selectos-agent .

2. Create a dedicated service account and install the agent:

       sudo useradd --system --home /var/lib/selectos-agent --shell /usr/sbin/nologin selectos-agent
       sudo install -d -o selectos-agent -g selectos-agent -m 0700 /var/lib/selectos-agent
       sudo install -m 0755 selectos-agent /usr/local/bin/selectos-agent

3. Create /etc/selectos-agent.env with the server URL, a unique SELECTOS_DEVICE_ID, the enrollment secret, and state file path. The URL must use the same trusted HTTPS reverse proxy for production. Protect the file with chmod 600.
4. Install selectos-agent.service to /etc/systemd/system/, then run:

       sudo systemctl daemon-reload
       sudo systemctl enable --now selectos-agent
       sudo journalctl -u selectos-agent -f

The agent enrolls on first run and writes its device token to /var/lib/selectos-agent/credentials.json with restrictive permissions. Remove SELECTOS_ENROLLMENT_TOKEN from the service environment after enrollment if you want to reduce secret exposure; the current agent only reads it when no stored device token exists.

The legacy agent dashboard marks a device online when its last heartbeat is less than two minutes old. This online/heartbeat status is not the status model for the Native one-time audit.

## Backups and restore

Create a compressed backup on the Debian host:

    cd auth/server
    bash scripts/backup.sh

Backups are written to auth/server/backups, which is mounted read-only into the API container for inventory display. The script retains the most recent 30 days of compressed backup files. Store an additional copy on separate storage; a Docker volume or same-disk backup is not disaster recovery.

Restore is destructive and interactive:

    bash scripts/restore.sh /path/to/selectos-YYYYMMDDTHHMMSSZ.sql.gz

The script requires typing RESTORE. Stop dependent services if necessary, verify the backup source, and validate the application after restore. Never run docker compose down -v unless you intend to delete the PostgreSQL volume.

## API endpoints

- Public health: GET /healthz
- Admin login: POST /v1/auth/login
- Admin identity: GET /v1/auth/me
- Admin overview and host metrics: GET /v1/admin/overview, GET /v1/admin/metrics
- Device inventory and revoke: GET /v1/admin/devices, PATCH /v1/admin/devices/{id}/status
- Audit and backup inventory: GET /v1/admin/events, GET /v1/admin/backups
- Legacy agent enrollment: POST /v1/devices/enroll with X-SelectOS-Enrollment-Token
- Legacy agent heartbeat: POST /v1/devices/heartbeat with per-device Bearer token
- Native one-time audit upload: POST /v1/native/audits with X-SelectOS-Audit-Token
- Native audit history: GET /v1/admin/native-audits with administrator bearer token

The Native one-time audit upload receiver is implemented at `POST /v1/native/audits`. The UEFI manager reads `\\EFI\\SelectOS\\native-audit.conf` from its boot volume; configure `url=http://SERVER-IP:8088/v1/native/audits`, `device_id=...`, and `token=...` on separate lines. The token must match `SELECTOS_NATIVE_AUDIT_TOKEN`. The current UEFI transport supports IPv4 HTTP only (no TLS), so use it only on a trusted isolated LAN or protect it behind a trusted network boundary.

All /v1/admin endpoints require an administrator bearer token. Legacy device enrollment requires the shared enrollment secret. Legacy heartbeats require the per-device token. Native audits use the separate `SELECTOS_NATIVE_AUDIT_TOKEN` generated by setup. The receiver accepts a 64 KiB maximum JSON snapshot, deduplicates by `audit_id`, and stores the full payload in PostgreSQL. The Startup audits dashboard shows the latest 200 accepted records. The UEFI sender reports firmware vendor/revision, available SMBIOS Type 0/1/2 identifiers, and the selected boot-entry label/path. Missing configuration, network failure, and timeout are fail-open; the sender makes no NVRAM or disk writes. PostgreSQL is not published to the host network.

## Operational checks

- Verify the admin login and that non-admin users receive HTTP 403 on admin endpoints.
- Enroll one test PC and confirm it appears online, then stop the agent and confirm it becomes offline after two minutes.
- Revoke the test device and confirm the previous token receives HTTP 401.
- Create a backup, verify gzip integrity, and test restoration into a disposable database before relying on it.
- Test dashboard access from an authorized LAN client over TLS.
- Confirm booting and OS selection still works with the server powered off and the network disconnected.
