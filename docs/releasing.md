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

### Configure Trusted Publishing

Use a separate [TestPyPI account](https://test.pypi.org/account/register/).
Verify the email, set up two-factor authentication and save recovery codes
privately. Under [TestPyPI publishing](https://test.pypi.org/manage/account/publishing/),
choose GitHub and add a pending publisher with these values.

| Field | TestPyPI | Production PyPI |
|---|---|---|
| Project | `shuttle-ipc` | `shuttle-ipc` |
| Owner | `sheepfling` | `sheepfling` |
| Repository | `shm-ring-lab` | `shm-ring-lab` |
| Workflow filename | `publish.yml` | `publish.yml` |
| Environment | `testpypi` | `pypi` |

For a later production release use the separate
[PyPI publishing page](https://pypi.org/manage/account/publishing/).
The first successful upload creates the project. Pending publishers
do not reserve names. If you already own a project, use its publishing
settings instead. No long-lived token is needed. See the
[Trusted Publishing guide](https://docs.pypi.org/trusted-publishers/creating-a-project-through-oidc/).

Both [GitHub environments](https://github.com/sheepfling/shm-ring-lab/settings/environments)
restrict deployments to the `main` branch and require approval by
`sheepfling`. The maintainer can approve their own manual run. Do not
grant pull requests the upload permission.

### Stage, rehearse and publish

[Publish Shuttle IPC](../.github/workflows/publish.yml) pins the reviewed
artifact from run `52608119939` and checks the exact four files against
[the committed hashes](rehearsals/460b92e.sha256). For a new candidate,
review and update both the run ID and the manifest path in
[tools/registry.py](../tools/registry.py) together. If the artifact expires,
run a fresh rehearsal and review the new hashes. Do not silently rebuild
an already staged release.

Run the following from the repository root with the release dependencies
installed. Use a fresh output path for staging. The manifest stays outside
the upload directory.

```sh
python -m tools.registry stage candidate upload
python -m tools.release verify --output upload
python -m tools.registry check local
```

Pull requests touching the publishing workflow run an offline rehearsal.
After the workflow reaches `main`, open
[GitHub Actions](https://github.com/sheepfling/shm-ring-lab/actions/workflows/publish.yml),
choose **Run workflow** on `main` and select a destination.

1. **rehearse** runs the offline checks without an upload.
2. **testpypi** pauses for environment approval, uploads the reviewed
   source archive and wheels, then verifies the index hashes and installs
   the matching wheel in a clean environment on Linux, Windows and Intel
   macOS. If installation fails after upload, rerun the failed checks.
   Avoid resubmitting files already on the index.
3. **pypi** requires a separate manual run. First qualify the release
   artifacts downstream and review reliability results. The workflow
   checks TestPyPI on all three hosts before requesting production
   approval. It promotes the same files, then repeats the checks on PyPI.

To repeat just the index checks without uploading, use
`python -m tools.registry check testpypi` or
`python -m tools.registry check pypi`. Each checks the release inventory,
downloads a compatible wheel from a single index, verifies its hash before
installation and exercises typing, wait settings and duplex messaging.
Tagging remains a separate decision.
