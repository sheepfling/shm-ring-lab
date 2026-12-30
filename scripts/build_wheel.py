"""Build one wheel plus an installed C++ reference peer from the same checkout."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def run(*args):
    print("+", *args, flush=True)
    subprocess.run(args, check=True)


def build(output, manylinux):
    output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        wheels = work / "raw" if manylinux else output
        run(sys.executable, "-m", "pip", "wheel", "--no-deps", "-w", wheels, ROOT)
        if manylinux:
            wheel, = wheels.glob("*.whl")
            run("auditwheel", "repair", "--plat", "manylinux_2_28_x86_64", "-w", output, wheel)

        for name, source, flags in (
            ("core", ROOT, ["-DBUILD_TESTING=OFF", "-DSHUTTLE_BUILD_EXAMPLES=OFF",
                            "-DCMAKE_INSTALL_LIBDIR=lib"]),
            ("peer", ROOT / "tests/python", [f"-DCMAKE_PREFIX_PATH={work / 'prefix'}"]),
        ):
            prefix = work / "prefix" if name == "core" else output
            run("cmake", "-S", source, "-B", work / name, "-DCMAKE_BUILD_TYPE=Release", *flags)
            run("cmake", "--build", work / name, "--config", "Release", "--parallel",
                os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", "2"))
            run("cmake", "--install", work / name, "--config", "Release", "--prefix", prefix)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "dist")
    parser.add_argument("--manylinux", action="store_true", help="repair inside the x86-64 manylinux image")
    args = parser.parse_args()
    build(args.output.resolve(), args.manylinux)
