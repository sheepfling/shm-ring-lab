"""Offline regression tests for the maintainer commands."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
from zipfile import ZipFile

from tools.distributions import (
    ROOT,
    STEM,
    TAG,
    VERSION,
    check_metadata,
    check_wheel,
    target,
    verify,
)
from tools.wheels import build


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.out = Path(folder.name)

    def test_version_and_tag(self):
        self.assertEqual(TAG, f"v{VERSION}")
        result = subprocess.run(
            [
                sys.executable,
                "-m",
                "tools.release",
                "prepare",
                "v9.9.9",
                "--output",
                self.out,
            ],
            cwd=ROOT,
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(f"expected tag {TAG}", result.stderr)
        self.assertFalse((self.out / "SHA256SUMS").exists())

    def test_reject_stale_outputs(self):
        (self.out / "old.whl").touch()
        with self.assertRaisesRegex(ValueError, "empty output"):
            build(self.out, False)
        with self.assertRaisesRegex(ValueError, "source distribution"):
            verify(self.out)

    def test_reject_incomplete_and_mistagged_wheels(self):
        for abi, error in [("cp312", "abi3"), ("abi3", "missing")]:
            path = self.out / f"{STEM}-cp312-{abi}-win_amd64.whl"
            with ZipFile(path, "w"):
                pass
            with self.assertRaisesRegex(ValueError, error):
                check_wheel(path)

    def test_reject_unexpected_metadata(self):
        metadata = f"Name: shuttle-ipc\nVersion: {VERSION}\nRequires-Python: >=3.12\nLicense-Expression: MIT\n"
        check_metadata(metadata.encode())
        with self.assertRaisesRegex(ValueError, "runtime dependencies"):
            check_metadata((metadata + "Requires-Dist: extra\n").encode())

    def test_reject_unrepaired_linux_wheels(self):
        with self.assertRaisesRegex(ValueError, "unsupported"):
            target({"linux_x86_64"})

    @patch("tools.distributions.check_source")
    @patch("tools.distributions.check_wheel", side_effect=lambda p: {p.stem})
    def test_release_requires_all_hosts_and_detects_changes(self, _wheel, _source):
        (self.out / f"{STEM}.tar.gz").touch()
        (self.out / "win_amd64.whl").touch()
        with self.assertRaisesRegex(ValueError, "one wheel per"):
            verify(self.out, complete=True)
        (self.out / "manylinux_2_28_x86_64.whl").touch()
        (self.out / "macosx_11_0_x86_64.whl").touch()
        verify(self.out, complete=True)
        manifest = self.out / "SHA256SUMS"
        self.assertEqual(len(manifest.read_text().splitlines()), 4)
        (self.out / "win_amd64.whl").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "SHA256SUMS"):
            verify(self.out, complete=True)
