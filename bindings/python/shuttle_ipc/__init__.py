"""Bounded shared-memory messages. All timeouts are in milliseconds."""

from __future__ import annotations

import sys
from contextlib import contextmanager
from threading import Lock
from typing import Iterator, NamedTuple, Self

from . import _native
from ._native import Options, QueueStats, Status, WaitOptions

__all__ = ["Duplex", "Options", "PollResult", "QueueStats", "ReceiveResult", "Session", "Status", "WaitOptions"]


class ReceiveResult(NamedTuple):
    status: Status
    message: bytes | None


class PollResult(NamedTuple):
    status: Status
    messages: tuple[bytes, ...]
    payload_bytes: int


class Session:
    """One SPSC direction. Use create() or open() and close the local handle after use."""

    def __init__(self, handle: _native.Session) -> None:
        self._handle: _native.Session | None = handle
        self._lock = Lock()

    @classmethod
    def create(cls, name: str, *, capacity: int = 16, max_payload_bytes: int = 4096,
               wait: WaitOptions = WaitOptions()) -> Self:
        return cls(_native.Session.create(name, capacity, max_payload_bytes, wait))

    @classmethod
    def open(cls, name: str, *, wait: WaitOptions = WaitOptions()) -> Self:
        return cls(_native.Session.open(name, wait))

    @staticmethod
    def remove(name: str) -> bool:
        """Remove a retired name only after all peers have detached."""
        return _native.Session.remove(name)

    @contextmanager
    def _use(self) -> Iterator[_native.Session]:
        # A native wait releases the GIL. Reject overlapping calls on the
        # same handle, including close(), without blocking a try operation.
        if not self._lock.acquire(blocking=False):
            raise RuntimeError("session is busy")
        try:
            if self._handle is None:
                raise RuntimeError("session is closed")
            yield self._handle
        finally:
            self._lock.release()

    def __enter__(self) -> Self:
        with self._use():
            return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    def close(self) -> None:
        """Release this local handle. Use close_writer() to signal end of stream."""
        if not self._lock.acquire(blocking=False):
            raise RuntimeError("session is busy")
        try:
            if self._handle is not None:
                self._handle._release()
                self._handle = None
        finally:
            self._lock.release()

    @property
    def options(self) -> Options:
        with self._use() as s:
            return s.options()

    @property
    def wait_options(self) -> WaitOptions:
        with self._use() as s:
            return s.wait_options()

    def claim_writer(self, timeout_ms: int = 1000) -> Status:
        with self._use() as s:
            return s.claim_writer(timeout_ms)

    def claim_reader(self, timeout_ms: int = 1000) -> Status:
        with self._use() as s:
            return s.claim_reader(timeout_ms)

    def send(self, data: bytes, timeout_ms: int = 1000) -> Status:
        with self._use() as s:
            return s.send(data, timeout_ms)

    def try_send(self, data: bytes) -> Status:
        with self._use() as s:
            return s.try_send(data)

    def receive(self, timeout_ms: int = 1000) -> ReceiveResult:
        with self._use() as s:
            return ReceiveResult(*s.receive(timeout_ms))

    def try_receive(self, max_bytes: int = sys.maxsize) -> ReceiveResult:
        with self._use() as s:
            return ReceiveResult(*s.try_receive(max_bytes))

    def poll(self, max_frames: int, max_bytes: int) -> PollResult:
        with self._use() as s:
            return PollResult(*s.poll(max_frames, max_bytes))

    def try_stats(self) -> QueueStats:
        with self._use() as s:
            return s.try_stats()

    def close_writer(self, timeout_ms: int = 1000) -> Status:
        with self._use() as s:
            return s.close_writer(timeout_ms)


class Duplex:
    """Two existing rings. Reverse the names when opening the other endpoint."""

    def __init__(self, outgoing: Session, incoming: Session) -> None:
        self.outgoing = outgoing
        self.incoming = incoming

    @classmethod
    def open(cls, outgoing_name: str, incoming_name: str, *,
             outgoing_wait: WaitOptions = WaitOptions(),
             incoming_wait: WaitOptions = WaitOptions()) -> Self:
        tx, rx = _native.open_duplex(outgoing_name, incoming_name, outgoing_wait, incoming_wait)
        return cls(Session(tx), Session(rx))

    def __enter__(self) -> Self:
        return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    def close(self) -> None:
        self.outgoing.close()
        self.incoming.close()
