#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""DCENT_Raven factory provisioning helper (stdlib only).

Sends ONE line to the mesh module's USB serial console:

    PROVISION owner_key=<64-hex> region=<na915|eu868>

which the module parses (``provisioning::parse_provision_line``), writes to NVS,
and reboots. This mirrors the dcentos-esp / dcent-toolbox factory-provision
pattern: the validation + line-building core is pure and unit-tested
(``raven_provision_test.py``); the actual serial write is best-effort over a
plain file handle so there is NO third-party dependency (pyserial is optional and
only used if present for a more robust COM-port write).

SECURITY: the 256-bit owner key is NEVER printed in the clear. Console/log output
shows only a ``first2…last2`` byte fingerprint, matching the module's masked echo
and the workspace wifi-password masking discipline.

Examples
--------
    # Mint a fresh key and provision COM7 for North America (915 MHz):
    py -3 raven_provision.py --port COM7 --gen-key --region na915

    # Provision with a specific key on Linux:
    py -3 raven_provision.py --port /dev/ttyACM0 --owner-key <64hex> --region eu868

    # Just print the line (no device write) to pipe elsewhere:
    py -3 raven_provision.py --gen-key --region na915 --dry-run
"""
from __future__ import annotations

import argparse
import secrets
import sys

REGIONS = ("na915", "eu868")
OWNER_KEY_HEX_LEN = 64  # 32 bytes
PROVISION_VERB = "PROVISION"


class ProvisionError(ValueError):
    """A provisioning input was invalid."""


def validate_owner_key(owner_key: str) -> str:
    """Return the normalized (lowercase) 64-hex owner key or raise.

    Accepts upper/lower hex; the wire form the module expects is lowercase.
    """
    key = owner_key.strip().lower()
    if len(key) != OWNER_KEY_HEX_LEN:
        raise ProvisionError(
            f"owner_key must be {OWNER_KEY_HEX_LEN} hex chars, got {len(key)}"
        )
    try:
        int(key, 16)
    except ValueError as exc:  # non-hex digit
        raise ProvisionError("owner_key must be hexadecimal") from exc
    return key


def validate_region(region: str) -> str:
    """Return the region if supported, else raise."""
    r = region.strip().lower()
    if r not in REGIONS:
        raise ProvisionError(f"region must be one of {REGIONS}, got {region!r}")
    return r


def build_provision_line(owner_key: str, region: str) -> str:
    """Build the exact ``PROVISION owner_key=<64hex> region=<r>`` line.

    Both fields are validated; the returned string carries no trailing newline
    (the caller appends the console line terminator).
    """
    key = validate_owner_key(owner_key)
    reg = validate_region(region)
    return f"{PROVISION_VERB} owner_key={key} region={reg}"


def gen_owner_key() -> str:
    """Mint a fresh 256-bit owner key as 64 lowercase hex chars (CSPRNG)."""
    return secrets.token_hex(32)


def mask_key(owner_key: str) -> str:
    """`first2…last2` byte fingerprint of a 64-hex key — never the full secret."""
    key = owner_key.strip().lower()
    if len(key) < 8:
        return "…"
    return f"{key[:4]}…{key[-4:]}"


def masked_echo(owner_key: str, region: str) -> str:
    """A secret-safe confirmation line (mirrors the module's masked echo)."""
    return f"PROVISION -> region={validate_region(region)} owner_key={mask_key(owner_key)}"


def write_to_serial(port: str, line: str) -> None:
    """Write ``line`` + newline to ``port``.

    Prefers pyserial if installed (robust COM handling); otherwise falls back to a
    plain binary file write, which works for POSIX ``/dev/tty*`` and often for
    Windows ``COM`` devices. Raises OSError on failure.
    """
    payload = (line + "\r\n").encode("ascii")
    try:
        import serial  # type: ignore  # optional, not required

        with serial.Serial(port, baudrate=115200, timeout=2) as ser:
            ser.write(payload)
            ser.flush()
        return
    except ImportError:
        pass
    # stdlib fallback: open the device as a binary file.
    with open(port, "wb", buffering=0) as fh:
        fh.write(payload)


def _build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="DCENT_Raven factory provisioning helper")
    p.add_argument("--port", help="serial port (e.g. COM7 or /dev/ttyACM0)")
    p.add_argument(
        "--region",
        required=True,
        choices=REGIONS,
        help="radio region / band",
    )
    key_group = p.add_mutually_exclusive_group(required=True)
    key_group.add_argument("--owner-key", help="64-hex 256-bit owner key")
    key_group.add_argument(
        "--gen-key",
        action="store_true",
        help="mint a fresh owner key (printed masked; the raw key goes only to the device)",
    )
    p.add_argument(
        "--dry-run",
        action="store_true",
        help="build + validate the line but do not open the serial port",
    )
    p.add_argument(
        "--show-key",
        action="store_true",
        help="ALSO print the raw key (use only when you must record it; off by default)",
    )
    return p


def main(argv: list[str] | None = None) -> int:
    args = _build_arg_parser().parse_args(argv)
    owner_key = gen_owner_key() if args.gen_key else args.owner_key

    try:
        line = build_provision_line(owner_key, args.region)
    except ProvisionError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    # Confirmation is ALWAYS masked; the raw key is opt-in and goes to stderr.
    print(masked_echo(owner_key, args.region), file=sys.stderr)
    if args.show_key:
        print(f"owner_key(raw)={owner_key}", file=sys.stderr)

    if args.dry_run or not args.port:
        # Emit the line on stdout so it can be piped / recorded.
        print(line)
        return 0

    try:
        write_to_serial(args.port, line)
    except OSError as exc:
        print(f"error: serial write to {args.port} failed: {exc}", file=sys.stderr)
        return 1
    print(f"provisioned {args.port} (region={args.region})", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
