"""Build, test and prepare Shuttle distributions without publishing them."""

import argparse
import platform
import subprocess
import sys
import tarfile
from importlib import metadata
from pathlib import Path
from zipfile import BadZipFile

from .distributions import PROJECT, ROOT, TAG, VERSION, digest, verify
from .wheels import build, check, run


def doctor() -> None:
    print(f"Shuttle {TAG} ({VERSION}) | {sys.executable} | {platform.platform()}")
    if sys.implementation.name != "cpython" or sys.version_info[:2] < (3, 12):
        raise ValueError("CPython 3.12 or newer required")
    for tool in ("pip", "build", "packaging", "twine"):
        print(tool, metadata.version(tool))
    run("cmake", "--version")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("doctor", help="report the interpreter and build tools")
    for command in ("build", "test", "verify", "prepare"):
        sub = commands.add_parser(command)
        sub.add_argument("--output", type=Path, default=ROOT / "dist" / str(VERSION))
        if command == "build":
            sub.add_argument(
                "--manylinux", action="store_true", help="repair inside manylinux"
            )
        elif command == "test":
            sub.add_argument("interpreters", nargs="*", default=[sys.executable])
        elif command == "prepare":
            sub.add_argument(
                "tag", help=f"expected tag {TAG}, no git changes or uploads"
            )
    args = parser.parse_args()
    if (
        PROJECT["version"] != str(VERSION)
        or VERSION.is_postrelease
        or VERSION.is_devrelease
        or VERSION.local
    ):
        parser.error("use a canonical release or prerelease in pyproject.toml")
    if args.action == "doctor":
        doctor()
        return
    directory = args.output.resolve()
    if args.action == "prepare" and args.tag != TAG:
        parser.error(f"expected tag {TAG}")
    if args.action == "build":
        build(directory, args.manylinux)
    paths = verify(directory, complete=args.action == "prepare")
    for path in paths:
        print(digest(path), path.name, flush=True)
    if args.action == "test":
        if len(paths) != 2:
            parser.error("test needs a single local wheel and its C++ peer")
        for interpreter in args.interpreters:
            check(paths[1], interpreter)
    elif args.action in ("prepare", "verify"):
        run(sys.executable, "-m", "twine", "check", "--strict", *paths)


if __name__ == "__main__":
    try:
        main()
    except (
        ValueError,
        OSError,
        metadata.PackageNotFoundError,
        BadZipFile,
        tarfile.TarError,
        subprocess.CalledProcessError,
        subprocess.TimeoutExpired,
    ) as exc:
        sys.exit(f"release check failed: {exc}")
