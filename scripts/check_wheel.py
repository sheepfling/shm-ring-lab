"""Install the exact wheel offline and run the full interop suite per interpreter."""

import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def check(wheel, interpreter):
    with tempfile.TemporaryDirectory() as folder:
        env = Path(folder) / "env"
        subprocess.run([interpreter, "-m", "venv", env], check=True)
        windows = sys.platform == "win32"
        python = env / ("Scripts/python.exe" if windows else "bin/python")
        peer = wheel.parent / "bin" / ("shuttle_peer.exe" if windows else "shuttle_peer")
        subprocess.run([python, "-Im", "pip", "install", "--no-index", "--no-deps", wheel], check=True)
        subprocess.run([python, "-I", ROOT / "tests/python/test_wheel.py", peer],
                       cwd=folder, check=True, timeout=120)


if __name__ == "__main__":
    wheel, = (ROOT / "dist").glob("*-cp312-abi3-*.whl")
    print(wheel.name, "sha256", hashlib.sha256(wheel.read_bytes()).hexdigest(), flush=True)
    for executable in sys.argv[1:] or [sys.executable]:
        check(wheel, executable)
