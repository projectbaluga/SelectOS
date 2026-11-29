# Authentication and Device-Connectivity Prototypes

This directory contains Go prototypes for a LAN API, administrator dashboard, Linux heartbeat agent, and command-line authentication client.

These components are not the final SelectOS product architecture. The target product requires SelectOS itself to manage PC monitoring and reporting without installing a separate agent inside Windows or Linux. The current Linux agent runs inside Linux and therefore does not satisfy that requirement.

Treat this code as prototype/reference implementation pending an architecture review. Its presence is not evidence that Native boot, agentless monitoring, or comprehensive auditing is complete.

See [Product Vision](../docs/PRODUCT-VISION.md), [Target Architecture](../docs/ARCHITECTURE.md), and [Control Center](../docs/CONTROL-CENTER.md).

The current API's transport, authentication, and deployment limitations remain applicable to prototype use. Do not expose it to untrusted networks; use TLS and appropriate firewall controls.
