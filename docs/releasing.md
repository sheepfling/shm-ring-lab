# Rehearse a Shuttle IPC release

The first public target is `v0.0.1a0`. Earlier numbers in benchmark and
integration reports identify development builds. No tag or upload is
created by the commands below. Use a fresh environment to test this reset
because installers consider the previous local 0.1.1 builds newer.

## Local build

Start at the repository root in a CPython 3.12+ environment with pip,
CMake 3.26+ and a C++20 toolchain. These tools run from the checkout.
Applications installing a wheel only need the supported Python interpreter.

```sh
python -m pip install -r tools/requirements.txt
python -m tools.release doctor
python -m unittest discover -s tests/release -v
python -m tools.release build
python -m tools.release test
python -m tools.release verify
```

The output directory defaults to `dist/0.0.1a0`. Pass `--output PATH` to
each command to use a different directory. Build requires an empty location.
It builds the source archive, builds a wheel **from that archive**, then
installs the C++ library in a temporary directory to compile a separate
reference peer. A local Linux wheel is machine specific. The hosted job
uses the manylinux image and repairs the Linux wheel with auditwheel.

Test installs the exact wheel offline into a new virtual environment and
runs the process suite against the reference peer. Supply interpreter paths
after `test` to check additional Python versions. Verify checks the metadata,
license, typing files, native extension, wheel tags, file hashes and sizes,
and runs Twine's strict metadata checks. To test the result in another
clean Python environment, use the directory containing your wheel.

```sh
python -m pip install --no-index --find-links dist/0.0.1a0 --only-binary=:all: shuttle-ipc==0.0.1a0
python -I -c "from shuttle_ipc import WaitOptions; print(WaitOptions().notification)"
```

## Optional consumer check

Run from the downstream checkout using the interpreter with the test
wheel installed. Isolated mode keeps the two repositories' `tools`
modules separate. The suite skips when the binding is absent, so confirm
that all four tests run.

```sh
python -IB -m unittest discover -s tools/distributed_organs -p "test_campus_shuttle.py" -v
```

## Candidate assembly

The [wheel workflow](../.github/workflows/wheels.yml) tests each wheel
on CPython 3.12 through 3.15. The rehearsal combines the Linux source
archive with the tested Windows x64, Linux x86-64 and Intel macOS wheels.
Apple Silicon runs separately. The workflow uploads the combined
`shuttle-release-candidate` artifact for review.

To reproduce assembly, put only those four distributions from the same
workflow run into an empty directory called `candidate`, then run

```sh
python -m tools.release prepare v0.0.1a0 --output candidate
python -m tools.release verify --output candidate
```

Prepare checks the requested tag, target set and artifacts and writes
`SHA256SUMS`. Existing checksums must match. Keep the manifest alongside
the immutable distributions. The C++ peer and local build output do not
belong in the candidate.

## Version and publication

Set the canonical version once in `pyproject.toml`. The release command
derives the tag by adding `v`. CMake uses the numeric part for version
matching and exports `Shuttle_FULL_VERSION` for exact prerelease checks.
When changing the target, update the rehearsal's expected tag, the sample
consumer's requested version and the installation examples. Use matching
builds for both processes.

Before publishing, qualify the candidate wheels in the downstream consumer,
review reliability results, and configure separate
[trusted publishers](https://docs.pypi.org/trusted-publishers/creating-a-project-through-oidc/)
for TestPyPI and PyPI. Rehearse on TestPyPI first. In a clean environment
on each target, install the exact alpha from that index and compare the
downloaded wheel hash with the approved manifest. Promote the tested files
without rebuilding. Publishing and tagging are separate release decisions.
