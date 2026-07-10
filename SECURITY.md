# Security Policy

DCENT_Raven bridges a Bitaxe (over the plaintext BAP UART) to a public LoRa mesh.
Mesh→miner control is **fail-closed** (monitor-only until owner auth is proven),
and the BAP `wifi_password` is parsed for liveness but never stored or
re-broadcast.

## Reporting a vulnerability

Email **security@d-central.tech** with details and a reproduction if you can.
Please do **not** open a public issue for a security report. We respond within
3 business days and coordinate disclosure.

Examples of in-scope issues: a mesh message that can retune/repool the miner
without owner auth, a credential leak over the mesh or in logs, or a BAP frame
that wedges the host parser.
