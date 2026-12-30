"""Verify the publication boundaries without calling a package index."""

import json
import tempfile
import unittest
from io import BytesIO
from pathlib import Path
from unittest.mock import patch

from tools import registry


class RegistryTests(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)

    def test_modified_candidate_cannot_supply_its_own_checksums(self):
        for name in registry.approved():
            (self.root / name).write_bytes(b"replacement")
        (self.root / "SHA256SUMS").write_text("replacement")
        dest = self.root / "upload"
        with self.assertRaisesRegex(ValueError, "unapproved distribution"):
            registry.stage(self.root, dest)
        self.assertFalse(dest.exists())

    def test_extra_file_rejected(self):
        (self.root / "extra.whl").touch()
        with self.assertRaisesRegex(ValueError, "file set"):
            registry.stage(self.root, self.root / "upload")

    @patch("tools.registry.subprocess.run")
    @patch("tools.registry.urlopen")
    def test_missing_or_yanked_release_stops_before_install(self, request, run):
        files = [
            {"filename": name, "digests": {"sha256": sha}, "yanked": True}
            for name, sha in registry.approved().items()
        ]
        request.return_value = BytesIO(json.dumps({"urls": files}).encode())
        with self.assertRaisesRegex(ValueError, "exact approved release"):
            registry.fetch("testpypi", self.root, self.root)
        self.assertTrue(request.call_args.args[0].startswith("https://test.pypi.org/"))
        run.assert_not_called()

    @patch("tools.registry.subprocess.run")
    @patch("tools.registry.published")
    def test_unapproved_download_blocked(self, published, run):
        published.return_value = registry.approved()
        (self.root / "modified.whl").touch()
        with self.assertRaisesRegex(ValueError, "unapproved wheel"):
            registry.fetch("testpypi", self.root, self.root)
        args = run.call_args.args[0]
        self.assertIn("https://test.pypi.org/simple/", args)
        self.assertIn("--no-deps", args)
        self.assertIn("--only-binary=:all:", args)
        self.assertNotIn("--extra-index-url", args)
