# SelectOS Authentication CLI Client — Prototype

This Go command-line client is a reference implementation for testing the LAN authentication API and a device-local offline credential cache. It is not integrated into the Native startup flow or a graphical SelectOS interface.

This prototype is not the intended PC monitoring architecture. The SelectOS product vision is to preserve and launch existing operating systems while SelectOS itself provides the management/monitoring layer; it does not call for a separate authentication or monitoring agent inside each managed OS.

## Build
```sh
cd auth/client
go mod tidy
go build -o selectos-auth-client .
```

## Scope and limitations
The client tests credential verification and local cache behavior only. It does not install SelectOS beside Windows/Linux, discover installed operating systems, launch an OS, provide agentless runtime monitoring, or send comprehensive PC telemetry to the Control Center.

Use only in a controlled development environment. Current API transport and prototype security limitations are documented in [auth/server/README.md](../server/README.md).
