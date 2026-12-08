# Decision: V1 ABI, ownership, and peer exit

**Scope:** the C++ V1 correctness lab. This decision closes the design
questions in [issue #4](https://github.com/sheepfling/shm-ring-lab/issues/4).
It does not define a portable format or add an implementation feature.

| Question | V1 decision |
| --- | --- |
| Compatibility | Keep the transient, native-layout ABI. Run peers from the same build on the same host. Layout checks reject known mismatches; equality of header size is not a portable ABI guarantee. For different builds, platforms or languages, use a separately specified serialized protocol and synchronization contract. The Java and Python examples are not V1 peers. |
| Ownership | The application/supervisor chooses a fresh name, creates each directional session once, waits for readiness, and owns teardown. One writer and one reader per ring. The stored PID helps reject competing roles; it is not a liveness credential, lease or automatic takeover token. |
| Normal shutdown | Close each writer, drain queued frames, then exit. The creator/operator removes POSIX names only after all peers exit and cannot reopen them. Windows releases a name after its last handle closes. |
| Peer death | Treat deadlines as incomplete operations, not evidence of death. A supervisor that needs stronger evidence observes the actual child/process handle outside the ring. An abandoned Windows mutex fails the session; a lost POSIX semaphore permit causes a bounded timeout. Either way, retire the entire affected session and create a fresh name. Do not repair frames, recycle roles or reuse a name while a stale peer can still access it. |

For duplex, coordinate teardown of both directional sessions at the application
level. Role loss can make a request outcome unknown even if the reply ring
still works. No retries, idempotency rules or durable replay are supplied by
the ring.

This selects the behavior already tested in the native suite (layout rejection,
role ownership, writer close/drain, idle peer exit, dead synchronization owner,
fresh-name recreation, and duplex directions). See [protocol details](protocol-v1.md)
and the [verification backlog](verification-backlog.md). A portable ABI, lease,
process supervisor and recovery protocol are out of scope for this baseline.
