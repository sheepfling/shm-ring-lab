"""Shared release identity and offline validation of the distribution set."""

import base64
import csv
import hashlib
import io
import tarfile
import tomllib
from email.parser import BytesParser
from pathlib import Path
from zipfile import ZipFile

from packaging.tags import parse_tag
from packaging.utils import parse_wheel_filename
from packaging.version import Version

ROOT = Path(__file__).resolve().parents[1]
PROJECT = tomllib.loads((ROOT / "pyproject.toml").read_text("utf-8"))["project"]
VERSION = Version(PROJECT["version"])
TAG = f"v{VERSION}"
STEM = f"shuttle_ipc-{VERSION}"
PACKAGE = {"__init__.py", "_native.pyi", "py.typed"}
TARGETS = {"windows", "linux", "macos-intel"}


def digest(path: Path) -> str:
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def check_metadata(data: bytes) -> None:
    metadata = BytesParser().parsebytes(data)
    expected = {
        "Name": "shuttle-ipc",
        "Version": str(VERSION),
        "Requires-Python": PROJECT["requires-python"],
        "License-Expression": "MIT",
    }
    for key, value in expected.items():
        if metadata.get_all(key) != [value]:
            raise ValueError(f"expected {key} {value}, found {metadata.get_all(key)}")
    if metadata.get_all("Requires-Dist"):
        raise ValueError("unexpected runtime dependencies")


def check_source(path: Path) -> None:
    if path.name != f"{STEM}.tar.gz":
        raise ValueError(f"unexpected source distribution {path.name}")
    with tarfile.open(path, "r:gz") as archive:
        required = {
            "LICENSE",
            "pyproject.toml",
            "CMakeLists.txt",
            "PKG-INFO",
            "bindings/python/module.cpp",
            "bindings/python/CMakeLists.txt",
            "bindings/python/README.md",
            "include/shm_ring_lab/session.hpp",
            "src/session.cpp",
            "src/platform/pipe_windows.cpp",
            "src/platform/pipe_posix.cpp",
        }
        required.update("bindings/python/shuttle_ipc/" + f for f in PACKAGE)
        missing = {f"{STEM}/{f}" for f in required}.difference(archive.getnames())
        if missing:
            raise ValueError(f"incomplete source archive: {sorted(missing)}")
        info = archive.extractfile(f"{STEM}/PKG-INFO")
        if info is None:
            raise ValueError("missing source metadata")
        check_metadata(info.read())


def check_wheel(path: Path) -> set[str]:
    name, version, build, tags = parse_wheel_filename(path.name)
    if (
        name != "shuttle-ipc"
        or version != VERSION
        or build
        or not path.name.startswith(STEM + "-")
    ):
        raise ValueError(f"unexpected wheel {path.name}")
    if any((t.interpreter, t.abi) != ("cp312", "abi3") for t in tags):
        raise ValueError("expected a cp312-abi3 wheel")
    info = f"{STEM}.dist-info"
    with ZipFile(path) as archive:
        names = set(archive.namelist())
        required = {f"shuttle_ipc/{f}" for f in PACKAGE}
        required.update(
            f"{info}/{f}" for f in ("licenses/LICENSE", "METADATA", "WHEEL", "RECORD")
        )
        if not required <= names or len(names) != len(archive.namelist()):
            raise ValueError(
                f"missing or duplicate wheel files: {sorted(required - names)}"
            )
        platforms = {t.platform for t in tags}
        ext = ".pyd" if platforms == {"win_amd64"} else ".so"
        if not any(
            f.startswith("shuttle_ipc/_native.") and f.endswith(ext) for f in names
        ):
            raise ValueError("missing native module")
        check_metadata(archive.read(f"{info}/METADATA"))
        headers = BytesParser().parsebytes(archive.read(f"{info}/WHEEL"))
        if {
            t for value in headers.get_all("Tag", []) for t in parse_tag(value)
        } != tags:
            raise ValueError("wheel tag mismatch")
        remaining = {n for n in names if not n.endswith("/")}
        records = archive.read(f"{info}/RECORD").decode("utf-8")
        for member, checksum, size in csv.reader(io.StringIO(records)):
            if member not in remaining:
                raise ValueError(f"unexpected RECORD entry {member}")
            remaining.remove(member)
            if member == f"{info}/RECORD":
                continue
            content = archive.read(member)
            actual = (
                base64.urlsafe_b64encode(hashlib.sha256(content).digest())
                .rstrip(b"=")
                .decode()
            )
            if checksum != f"sha256={actual}" or size != str(len(content)):
                raise ValueError(f"invalid RECORD for {member}")
        if remaining:
            raise ValueError(f"unrecorded files: {sorted(remaining)}")
    return platforms


def target(platforms: set[str]) -> str:
    if platforms == {"win_amd64"}:
        return "windows"
    if "manylinux_2_28_x86_64" in platforms and all(
        p.startswith("manylinux_") and p.endswith("_x86_64") for p in platforms
    ):
        return "linux"
    if platforms and all(
        p.startswith("macosx_") and p.endswith("_x86_64") for p in platforms
    ):
        return "macos-intel"
    raise ValueError(f"unsupported alpha release target: {sorted(platforms)}")


def verify(directory: Path, *, complete: bool = False) -> list[Path]:
    sources = list(directory.glob("*.tar.gz"))
    wheels = sorted(directory.glob("*.whl"))
    if len(sources) != 1 or not wheels:
        raise ValueError("expected one source distribution and at least one wheel")
    check_source(sources[0])
    platforms = [check_wheel(w) for w in wheels]
    if complete:
        extras = set(directory.iterdir()).difference(
            sources + wheels + [directory / "SHA256SUMS"]
        )
        if extras:
            raise ValueError(
                f"unexpected files in candidate directory: {sorted(extras)}"
            )
        hosts = [target(p) for p in platforms]
        if set(hosts) != TARGETS or len(hosts) != len(TARGETS):
            raise ValueError(f"expected one wheel per x64 target, found {hosts}")
    paths = sources + wheels
    sums = "".join(f"{digest(p)}  {p.name}\n" for p in paths)
    manifest = directory / "SHA256SUMS"
    if manifest.exists() and manifest.read_text("utf-8") != sums:
        raise ValueError("SHA256SUMS differs from the distributions")
    if complete:
        manifest.write_text(sums, encoding="utf-8", newline="\n")
    return paths
