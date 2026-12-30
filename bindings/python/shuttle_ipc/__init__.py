"""Bounded shared-memory messages. All timeouts are in milliseconds."""

from __future__ import annotations

import sys
from typing import NamedTuple, Self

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
        self._handle: _native.Session = handle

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

    def __enter__(self) -> Self:
        self._handle.ensure_open()
        return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    def close(self) -> None:
        """Release this local handle. Use close_writer() to signal end of stream."""
        self._handle.close()

    @property
    def options(self) -> Options:
        return self._handle.options()

    @property
    def wait_options(self) -> WaitOptions:
        return self._handle.wait_options()

    def claim_writer(self, timeout_ms: int = 1000) -> Status:
        return self._handle.claim_writer(timeout_ms)

    def claim_reader(self, timeout_ms: int = 1000) -> Status:
        return self._handle.claim_reader(timeout_ms)

    def send(self, data: bytes, timeout_ms: int = 1000) -> Status:
        return self._handle.send(data, timeout_ms)

    def try_send(self, data: bytes) -> Status:
        return self._handle.try_send(data)

    def receive(self, timeout_ms: int = 1000) -> ReceiveResult:
        return ReceiveResult(*self._handle.receive(timeout_ms))

    def try_receive(self, max_bytes: int = sys.maxsize) -> ReceiveResult:
        return ReceiveResult(*self._handle.try_receive(max_bytes))

    def poll(self, max_frames: int, max_bytes: int) -> PollResult:
        return PollResult(*self._handle.poll(max_frames, max_bytes))

    def try_stats(self) -> QueueStats:
        return self._handle.try_stats()

    def close_writer(self, timeout_ms: int = 1000) -> Status:
        return self._handle.close_writer(timeout_ms)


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
