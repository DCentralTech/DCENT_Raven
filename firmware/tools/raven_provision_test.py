#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for raven_provision.py (stdlib unittest — no pytest needed).

Run:  py -3 raven_provision_test.py     (or `py -3 -m pytest raven_provision_test.py`)

Pins the PURE validation + line-building + masking core so the factory tool and
the module's Rust parser (`provisioning::parse_provision_line`) agree on the wire
grammar, and so the owner key can never leak through the masked echo.
"""
from __future__ import annotations

import unittest

import raven_provision as rp

HEX64 = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff"


class ValidateOwnerKey(unittest.TestCase):
    def test_accepts_64_hex_and_lowercases(self):
        self.assertEqual(rp.validate_owner_key(HEX64.upper()), HEX64)

    def test_rejects_wrong_length(self):
        with self.assertRaises(rp.ProvisionError):
            rp.validate_owner_key("deadbeef")

    def test_rejects_non_hex(self):
        with self.assertRaises(rp.ProvisionError):
            rp.validate_owner_key("z" * 64)


class ValidateRegion(unittest.TestCase):
    def test_accepts_supported(self):
        self.assertEqual(rp.validate_region("NA915"), "na915")
        self.assertEqual(rp.validate_region("eu868"), "eu868")

    def test_rejects_unknown(self):
        with self.assertRaises(rp.ProvisionError):
            rp.validate_region("jp920")


class BuildProvisionLine(unittest.TestCase):
    def test_exact_grammar(self):
        line = rp.build_provision_line(HEX64, "na915")
        self.assertEqual(line, f"PROVISION owner_key={HEX64} region=na915")

    def test_rejects_bad_inputs(self):
        with self.assertRaises(rp.ProvisionError):
            rp.build_provision_line("short", "na915")
        with self.assertRaises(rp.ProvisionError):
            rp.build_provision_line(HEX64, "zz")


class GenKey(unittest.TestCase):
    def test_gen_key_is_valid_64_hex_and_unique(self):
        a = rp.gen_owner_key()
        b = rp.gen_owner_key()
        self.assertEqual(len(a), 64)
        # A freshly minted key must validate through the same gate.
        self.assertEqual(rp.validate_owner_key(a), a)
        self.assertNotEqual(a, b)  # CSPRNG uniqueness (astronomically safe)


class Masking(unittest.TestCase):
    def test_masked_echo_never_leaks_key(self):
        echo = rp.masked_echo(HEX64, "na915")
        self.assertIn("na915", echo)
        self.assertNotIn(HEX64, echo)
        self.assertNotIn(HEX64[:16], echo)  # not even a 16-hex run survives
        self.assertIn("0011", echo)
        self.assertIn("eeff", echo)

    def test_mask_key_fingerprint(self):
        self.assertEqual(rp.mask_key(HEX64), "0011…eeff")


class MainCli(unittest.TestCase):
    def test_dry_run_prints_line_and_masks_on_stderr(self):
        import contextlib
        import io

        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = rp.main(["--gen-key", "--region", "na915", "--dry-run"])
        self.assertEqual(rc, 0)
        line = out.getvalue().strip()
        self.assertTrue(line.startswith("PROVISION owner_key="))
        self.assertIn("region=na915", line)
        # The masked confirmation went to stderr; the raw key is NOT on stderr.
        self.assertIn("owner_key=", err.getvalue())
        self.assertNotIn(line.split("owner_key=")[1].split(" ")[0], err.getvalue())

    def test_bad_region_choice_exits_nonzero(self):
        # argparse rejects an unknown --region choice with SystemExit(2).
        with self.assertRaises(SystemExit):
            rp.main(["--gen-key", "--region", "jp920", "--dry-run"])


if __name__ == "__main__":
    unittest.main()
