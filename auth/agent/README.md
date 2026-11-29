# SelectOS Linux Heartbeat Agent — Prototype Only

## Status
This is a Linux systemd agent prototype. It enrolls with the SelectOS LAN API and sends basic device heartbeats. It runs inside the installed Linux operating system.

This is not the target SelectOS endpoint architecture. The product requirement is for SelectOS itself to provide PC monitoring and auditing without installing a separate agent inside Windows or Linux. The current agent does not meet that requirement and must not be described as the final solution.

## Prototype behavior
The agent enrolls with a server-side enrollment secret, stores a per-device credential with restrictive permissions, and sends periodic heartbeats. It does not provide desktop login, remote command execution, reboot, or shutdown.

## Prototype installation
From a repository checkout, install Go and run:

```sh
sudo apt-get update
sudo apt-get install -y golang-go
sudo bash auth/agent/install-control-center-agent.sh
```

The installer prompts for the Control Center HTTPS URL, a unique device ID, and the enrollment token. HTTPS is required by default. HTTP is suitable only for an isolated lab test.

## Security notes
Use a unique device ID per machine, protect local credentials, validate TLS certificates, and revoke credentials when a device is retired. This prototype reports limited host data and is not a comprehensive audit system.

Do not deploy this agent as a workaround for the no-in-OS-agent product requirement without an explicit product decision. See [Target Architecture](../../docs/ARCHITECTURE.md).
