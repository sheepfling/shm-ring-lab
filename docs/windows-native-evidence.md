# Native Windows x64 qualification

Executed December 8, 2026 against merged source
[`98c028c`](https://github.com/sheepfling/shm-ring-lab/commit/98c028c4488abe1c0a2b81b40124ea03636b5d48).
This is native workstation evidence, not hosted CI or WSL.

| Environment | Observed |
| --- | --- |
| OS | Windows 11 Pro 26H2 x64, build 26300.9974 |
| Compiler | Visual Studio 2022 Community 17.14.37411.7; MSVC 19.44.35228.0 |
| SDK and CMake | Windows SDK 10.0.26100.0; CMake 4.3.4 |
| Execution | Same logon session, medium integrity, no elevation |

## Correctness and process proof

```bat
cmake --preset windows-msvc-x64
cmake --build --preset windows-msvc-x64-release --parallel
ctest --preset windows-msvc-x64-release -V
```

Build succeeded. The one registered CTest target passed all nine process
scenarios in 11.27 s, including rejection after mutex owner death and
successful recreation under a fresh name.

The [same-session walkthrough and integrity checklist](windows-proof-checklist.md)
were also exercised using a local CPython 3.15.1 harness to open three
independent Windows consoles for host, producer and consumer. The host stayed
alive until both peers exited. Full raw byte equality was checked, not merely
the message count. Cleanup and same-name recreation succeeded.

| Data | Messages | Raw bytes | SHA-256 |
| --- | ---: | ---: | --- |
| Three-line smoke | 3 | 18 | `3614c43294328563f8006b8e15fef4b4c5b3179c968e5b7cefcb6b16673a9584` |
| Ordered process proof (passed twice) | 5,000 | 170,000 | `97bcad46e053a3ff16fb546518843e7c9b3f700dfb9e7b2940ee02e758918a73` |

The same 5,000 Windows lines normalized to LF hash to
`29ac1b5138c2db00f5a2710813afc39a188e77496b56b9ce19c60d2c6db65507`,
matching the earlier Linux proof. That is a separate normalized comparison,
not the digest of the raw Windows files.

A separate Win32 probe opened both the named mapping and mutex while the host
was alive. It closed those probe handles before host exit. After the final
handle closed, `OpenFileMappingW` and `OpenMutexW` each failed with
`ERROR_FILE_NOT_FOUND` (2).

## Remaining boundary

No second user or second Windows session was exercised. Neither the
`Local\` namespace nor the default object DACL was independently qualified
as an access boundary by this run. Keep
[issue #2](https://github.com/sheepfling/shm-ring-lab/issues/2) open for that
distinct check. The RPC tutorial postdates this particular workstation run.
