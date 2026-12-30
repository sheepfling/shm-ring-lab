"""Build one wheel plus an installed C++ reference peer from the same checkout."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path

from .distributions import ROOT, VERSION


def run(*args):
    print("+", *args, flush=True)
    subprocess.run(args, check=True)


def build(output, manylinux):
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError(f"build requires an empty output directory: {output}")
    run(sys.executable, "-m", "build", "--sdist", "--outdir", output, ROOT)
    (source_archive,) = output.glob("*.tar.gz")
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        wheels = work / "raw" if manylinux else output
        run(
            sys.executable,
            "-m",
            "pip",
            "wheel",
            "--no-deps",
            "--no-cache-dir",
            "-w",
            wheels,
            source_archive,
        )
        if manylinux:
            (wheel,) = wheels.glob("*.whl")
            run(
                "auditwheel",
                "repair",
                "--plat",
                "manylinux_2_28_x86_64",
                "-w",
                output,
                wheel,
            )

        for name, source, flags in (
            (
                "core",
                ROOT,
                [
                    "-DBUILD_TESTING=OFF",
                    "-DSHUTTLE_BUILD_EXAMPLES=OFF",
                    "-DCMAKE_INSTALL_LIBDIR=lib",
                ],
            ),
            (
                "peer",
                ROOT / "tests/python",
                [
                    f"-DEXPECTED_VERSION={VERSION}",
                    f"-DCMAKE_PREFIX_PATH={work / 'prefix'}",
                ],
            ),
        ):
            prefix = work / "prefix" if name == "core" else output
            run(
                "cmake",
                "-S",
                source,
                "-B",
                work / name,
                "-DCMAKE_BUILD_TYPE=Release",
                *flags,
            )
            run(
                "cmake",
                "--build",
                work / name,
                "--config",
                "Release",
                "--parallel",
                os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "2"),
            )
            run(
                "cmake",
                "--install",
                work / name,
                "--config",
                "Release",
                "--prefix",
                prefix,
            )


def check(wheel, interpreter):
    with tempfile.TemporaryDirectory() as folder:
        env = Path(folder) / "env"
        subprocess.run([interpreter, "-m", "venv", env], check=True)
        windows = sys.platform == "win32"
        python = env / ("Scripts/python.exe" if windows else "bin/python")
        peer = (
            wheel.parent / "bin" / ("shuttle_peer.exe" if windows else "shuttle_peer")
        )
        subprocess.run(
            [python, "-Im", "pip", "install", "--no-index", "--no-deps", wheel],
            check=True,
        )
        run(
            python,
            "-I",
            "-c",
            "import importlib.metadata as m; import shuttle_ipc; "
            f"assert m.version('shuttle-ipc') == '{VERSION}'; print(shuttle_ipc.__file__)",
        )
        subprocess.run(
            [python, "-I", ROOT / "tests/python/test_wheel.py", peer],
            cwd=folder,
            check=True,
            timeout=120,
        )
