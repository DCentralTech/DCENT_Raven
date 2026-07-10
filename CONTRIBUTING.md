# Contributing to DCENT_Raven

Forks, clones, and pull requests are welcome — DCENT_Raven is an open invitation
to build, fork, and improve.

## Quick start

```
git clone https://github.com/DCentralTech/DCENT_Raven.git
cd DCENT_Raven
git checkout -b your-name/short-description
```

Then open a pull request. CI builds and runs the portable BAP-host host tests and
the provisioning-tool tests — they must be green.

## Firmware (portable BAP-host)

The portable BAP-host is host-buildable C++17 with no ESP-IDF / Arduino /
Meshtastic dependency (see `firmware/README.md`). Any C++17 compiler runs the
tests:

```
cd firmware
g++ -std=c++17 -Wall -Wextra -I modules/dcent_raven \
    modules/dcent_raven/BapHost.cpp test/host/test_bap_host.cpp \
    -o build/test_bap_host && ./build/test_bap_host
```

Expected: `113 checks, 0 failures / ALL TESTS PASSED`. Add a test for any
behavior change; keep the host-only, transport-agnostic design (no real UART in
the tests).

## Hardware

The pin-mux is frozen in `hardware/DESIGN_FREEZE.md` (`hardware/pinmap.yaml`).
Schematic capture and layout are the work ahead; when you propose a hardware
change, keep it consistent with the frozen pin-mux or update the freeze doc with
the rationale.

## Style

- C: transport-agnostic, header-only where possible; no dynamic allocation on the
  hot path.
- Python: stdlib-first; each tool has a hermetic `*_test.py`.
- Commit messages: imperative present tense, one-line summary < 72 chars + a body.

## Security

Report security issues (auth bypass, mesh-control gating flaw, credential leak) to
**security@d-central.tech** — see [`SECURITY.md`](SECURITY.md) — not a public issue.

## Licensing

By contributing you agree your changes ship under: firmware **GPL-3.0**
([`LICENSE-FIRMWARE`](LICENSE-FIRMWARE)); hardware **CERN-OHL-S-2.0**
([`LICENSE-HARDWARE`](LICENSE-HARDWARE)); tools/docs **MIT** ([`LICENSE`](LICENSE)).
There is no CLA; the open licenses cover the inbound = outbound model.
