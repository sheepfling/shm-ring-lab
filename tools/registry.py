"""Stage reviewed distributions and smoke-test the exact wheel in a fresh venv."""

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from urllib.error import URLError
from urllib.request import urlopen

from .distributions import ROOT, VERSION, digest, verify

MANIFEST = ROOT / "docs/rehearsals/460b92e.sha256"
INDEXES = {"testpypi": "https://test.pypi.org", "pypi": "https://pypi.org"}


def approved() -> dict[str, str]:
    pairs = [line.split("  ") for line in MANIFEST.read_text("utf-8").splitlines()]
    return {name: checksum for checksum, name in pairs}


def stage(source: Path, destination: Path) -> None:
    # The checksum file inside the downloaded artifact is insufficient on its own.
    expected = approved()
    if {p.name for p in source.iterdir()} != set(expected) | {"SHA256SUMS"}:
        raise ValueError("candidate file set differs from the reviewed manifest")
    for name, checksum in expected.items():
        if digest(source / name) != checksum:
            raise ValueError(f"unapproved distribution: {name}")
    paths = verify(source, complete=True)
    destination.mkdir(parents=True, exist_ok=False)
    for path in paths:
        shutil.copyfile(path, destination / path.name)
        print(expected[path.name], path.name)


def published(index: str) -> dict[str, str]:
    url = f"{INDEXES[index]}/pypi/shuttle-ipc/{VERSION}/json"
    with urlopen(url, timeout=15) as response:
        files = json.load(response)["urls"]
    return {
        item["filename"]: item["digests"]["sha256"]
        for item in files
        if not item["yanked"]
    }


def fetch(index: str, folder: Path, local: Path) -> Path:
    expected = approved()
    if index == "local":
        options = ["--no-index", "--find-links", str(local.resolve())]
    else:
        if published(index) != expected:
            raise ValueError(f"{index} does not list the exact approved release")
        options = ["--index-url", INDEXES[index] + "/simple/"]
    # Disable local pip configuration, extra indexes and caches.
    subprocess.run(
        [
            sys.executable,
            "-Im",
            "pip",
            "--isolated",
            "download",
            "--no-cache-dir",
            "--only-binary=:all:",
            "--no-deps",
            "--dest",
            folder,
            *options,
            f"shuttle-ipc=={VERSION}",
        ],
        check=True,
        timeout=90,
        env={**os.environ, "PIP_CONFIG_FILE": os.devnull},
    )
    (wheel,) = folder.glob("*.whl")
    if digest(wheel) != expected.get(wheel.name):
        raise ValueError(f"unapproved wheel: {wheel.name}")
    return wheel


def check(index: str, local: Path) -> None:
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        attempts = 1 if index == "local" else 6
        for attempt in range(attempts):
            folder = work / str(attempt)
            folder.mkdir()
            try:
                wheel = fetch(index, folder, local)
                break
            except (URLError, TimeoutError, subprocess.CalledProcessError, ValueError):
                if attempt + 1 == attempts:
                    raise
                time.sleep(10)
        env = work / "venv"
        subprocess.run([sys.executable, "-m", "venv", env], check=True, timeout=90)
        python = env / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        subprocess.run(
            [python, "-Im", "pip", "install", "--no-index", "--no-deps", wheel],
            check=True,
            cwd=work,
            timeout=60,
        )
        subprocess.run(
            [
                python,
                "-Im",
                "unittest",
                "discover",
                "-s",
                ROOT / "tests/python",
                "-p",
                "test_wheel.py",
                "-k",
                "test_installed_typing",
                "-k",
                "test_duplex",
                "-k",
                "test_wait_options",
                "-v",
            ],
            check=True,
            cwd=work,
            timeout=60,
        )
        print(f"Verified {index} {wheel.name} {digest(wheel)}")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    staging = sub.add_parser("stage")
    staging.add_argument("source", type=Path)
    staging.add_argument("destination", type=Path)
    smoke = sub.add_parser("check")
    smoke.add_argument("index", choices=["local", *INDEXES])
    smoke.add_argument("--local", type=Path, default=Path("upload"))
    args = parser.parse_args()
    if args.command == "stage":
        stage(args.source, args.destination)
    else:
        check(args.index, args.local)


if __name__ == "__main__":
    main()
