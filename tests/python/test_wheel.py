"""Use python -I with an installed wheel and an independently installed C++ peer."""

import contextlib
import importlib.metadata
import itertools
import platform
import secrets
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

from shuttle_ipc import Duplex, Session, Status, WaitOptions


def fresh():
    return "m3_" + secrets.token_hex(9)


def frame(index):
    if index == 0:
        return b""
    if index == 1:
        return b"\xff\0\x80\0"
    if index == 2:
        return bytes(range(256)) * 4096
    return bytes([index]) * index


def python_peer(backend, mode, name, ready):
    with Session.open(name, wait=WaitOptions(spin_us=0, notification=backend)) as ring:
        if mode == "write":
            assert ring.claim_writer() == Status.OK
            assert ring.try_send(frame(0)) == Status.OK
            assert ring.try_send(frame(1)) == Status.OK
            assert ring.try_send(frame(2)) == Status.WOULD_BLOCK
            Path(ready).touch()
            for i in range(2, 67):
                assert ring.send(frame(i), 5000) == Status.OK, i
            assert ring.close_writer() == Status.OK
        else:
            assert ring.claim_reader() == Status.OK
            for i in range(67):
                status, message = ring.receive(5000)
                assert status == Status.OK and message == frame(i), (i, status)
            assert ring.receive(5000) == (Status.CLOSED, None)


@contextlib.contextmanager
def child(command):
    proc = subprocess.Popen(command)
    try:
        yield proc
    finally:
        if proc.poll() is None:
            proc.kill()
        proc.wait(timeout=5)


class WheelTests(unittest.TestCase):
    def create(self, capacity=2, size=16):
        name = fresh()
        ring = Session.create(name, capacity=capacity, max_payload_bytes=size)
        self.addCleanup(lambda: self.assertTrue(Session.remove(name)))
        self.addCleanup(ring.close)
        return name, ring

    def test_installed_typing(self):
        package = importlib.metadata.distribution("shuttle-ipc")
        for name in ("py.typed", "_native.pyi"):
            self.assertTrue(package.locate_file(f"shuttle_ipc/{name}").is_file(), name)
        self.assertEqual(WaitOptions().notification, "native")

    def test_process_matrix(self):
        # Exercise both wake directions across independently configured peers.
        commands = {
            "Python/native": [sys.executable, "-I", __file__, "native"],
            "Python/pipe": [sys.executable, "-I", __file__, "pipe"],
            "C++": [str(PEER)],
        }
        for sender, receiver in itertools.product(commands, repeat=2):
            with self.subTest(sender=sender, receiver=receiver), tempfile.TemporaryDirectory() as tmp:
                name, owner = self.create(size=1 << 20)
                ready = str(Path(tmp) / "full")
                with child(commands[sender] + ["write", name, ready]) as writer:
                    deadline = time.monotonic() + 8
                    while not Path(ready).exists():
                        self.assertIsNone(writer.poll(), "writer exited before pressure check")
                        self.assertLess(time.monotonic(), deadline)
                        time.sleep(0.005)
                    with child(commands[receiver] + ["read", name, ready]) as reader:
                        self.assertEqual(writer.wait(timeout=15), 0)
                        self.assertEqual(reader.wait(timeout=15), 0)
                stats = owner.try_stats()
                self.assertEqual((stats.status, stats.queued_frames, stats.writer_closed),
                                 (Status.OK, 0, True))
                owner.close()
                self.assertTrue(Session.remove(name))
                with Session.create(name):
                    pass
                print(f"PASS {sender} -> {receiver}", flush=True)

    def test_budget_and_ownership(self):
        name, tx = self.create()
        with Session.open(name) as rx:
            self.assertEqual((rx.options.capacity, rx.options.max_payload_bytes), (2, 16))
            self.assertEqual(rx.try_receive(), (Status.EMPTY, None))
            self.assertEqual(rx.receive(5).status, Status.TIMEOUT)
            self.assertEqual(tx.send(b"0" * 17), Status.TOO_LARGE)
            with self.assertRaises(TypeError):
                tx.send(bytearray(b"x"))
            self.assertEqual(tx.try_send(b""), Status.OK)
            self.assertEqual(tx.send(b"\0abc"), Status.OK)
            self.assertEqual(tx.try_send(b"x"), Status.WOULD_BLOCK)
            self.assertEqual(tx.try_stats().writer_full_events, 1)
            self.assertEqual(rx.poll(1, 0), (Status.OK, (b"",), 0))
            self.assertEqual(rx.try_receive(3), (Status.BUDGET_TOO_SMALL, None))
            self.assertEqual(tx.try_send(b"x"), Status.OK)
            self.assertEqual(tx.close_writer(), Status.OK)
            batch = rx.poll(2, 5)
            self.assertEqual(rx.poll(1, 5).status, Status.CLOSED)
        self.assertEqual(batch, (Status.OK, (b"\0abc", b"x"), 5))
        rx.close()
        with self.assertRaises(RuntimeError):
            rx.receive()

    def test_wait_options(self):
        a, owner = self.create()
        b, _ = self.create()
        parked = WaitOptions(spin_us=0)
        polling = WaitOptions(spin_us=3, poll_interval_us=1000)
        with Duplex.open(a, b, outgoing_wait=polling, incoming_wait=parked) as pair:
            self.assertEqual(owner.wait_options.spin_us, 50)
            self.assertEqual(pair.outgoing.wait_options.poll_interval_us, 1000)
            self.assertEqual(pair.outgoing.wait_options.spin_us, 3)
            self.assertEqual(pair.incoming.wait_options.spin_us, 0)
            self.assertEqual(pair.incoming.wait_options.poll_interval_us, 0)
            self.assertEqual(pair.incoming.receive(5).status, Status.TIMEOUT)
            self.assertGreater(pair.incoming.try_stats().wait_calls, 0)
            self.assertEqual(pair.incoming.try_receive().status, Status.EMPTY)
        self.assertEqual(parked.notification, "native")
        self.assertEqual(polling.notification, "poll")
        self.assertEqual(WaitOptions(notification="poll").poll_interval_us, 1000)
        with self.assertRaises(ValueError):
            WaitOptions(notification="unknown")
        with self.assertRaises(ValueError):
            WaitOptions(notification="pipe", poll_interval_us=1)
        with self.assertRaises(TypeError):
            WaitOptions(spin_us=-1)
        with Duplex.open(a, b, incoming_wait=WaitOptions(notification="pipe")) as pair:
            self.assertEqual(pair.incoming.wait_options.notification, "pipe")
            self.assertEqual(pair.outgoing.wait_options.notification, "native")

    def test_duplex(self):
        a, _ = self.create()
        b, _ = self.create()
        with self.assertRaises(ValueError):
            Duplex.open(a, a.upper())
        with Duplex.open(a, b) as left, Duplex.open(b, a) as right:
            self.assertEqual(left.outgoing.send(b"request"), Status.OK)
            self.assertEqual(left.outgoing.close_writer(), Status.OK)
            self.assertEqual(right.incoming.receive().message, b"request")
            self.assertEqual(right.incoming.receive().status, Status.CLOSED)
            self.assertEqual(right.outgoing.send(b"reply"), Status.OK)
            self.assertEqual(left.incoming.receive().message, b"reply")
            self.assertEqual(right.outgoing.close_writer(), Status.OK)
            self.assertEqual(left.incoming.receive().status, Status.CLOSED)
        with self.assertRaises(RuntimeError):
            left.incoming.poll(1, 1)

    def test_close_with_retained_traceback(self):
        name, ring = self.create()
        try:
            with ring:
                ring.send(bytearray(b"invalid"))
        except TypeError as error:
            traceback = error.__traceback__
        else:
            self.fail("mutable input unexpectedly accepted")
        # A traceback keeps the send frame's local native object reachable.
        # On Windows the last handle must still be released at context exit.
        self.assertTrue(Session.remove(name))
        with Session.create(name):
            self.assertIsNotNone(traceback)

    def _wait_until_busy(self, session, timeout=2):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                session.try_stats()
            except RuntimeError as error:
                if str(error) == "session is busy":
                    return
                raise
            time.sleep(0.001)
        self.fail("session did not become busy")

    def test_wait_releases_gil(self):
        name, tx = self.create()
        results = []
        with Session.open(name) as rx:
            thread = threading.Thread(target=lambda: results.append(rx.receive(3000)))
            thread.start()
            try:
                # Another thread can run Python while receive is inside the OS wait.
                self._wait_until_busy(rx)
                with self.assertRaisesRegex(RuntimeError, "^session is busy$"):
                    rx.close()
                self.assertEqual(tx.send(b"wake"), Status.OK)
            finally:
                thread.join(5)
            self.assertEqual(results, [(Status.OK, b"wake")])

    def test_closed_and_busy_from_threads(self):
        name, tx = self.create()
        rx = Session.open(name)
        self.addCleanup(rx.close)
        started = threading.Event()
        finished = []

        def blocked():
            started.set()
            finished.append(rx.receive(3000))

        thread = threading.Thread(target=blocked)
        thread.start()
        self.assertTrue(started.wait(2))
        self._wait_until_busy(rx)
        errors = []

        def collide(action):
            try:
                action()
            except RuntimeError as error:
                errors.append(str(error))

        workers = [
            threading.Thread(target=collide, args=(rx.close,)),
            threading.Thread(target=collide, args=(lambda: rx.receive(0),)),
            threading.Thread(target=collide, args=(rx.try_stats,)),
        ]
        for worker in workers:
            worker.start()
        for worker in workers:
            worker.join(2)
        self.assertEqual(errors, ["session is busy"] * 3)
        self.assertEqual(tx.send(b"wake"), Status.OK)
        thread.join(5)
        self.assertEqual(finished, [(Status.OK, b"wake")])
        rx.close()
        rx.close()
        with self.assertRaisesRegex(RuntimeError, "^session is closed$"):
            rx.receive()
        with self.assertRaisesRegex(RuntimeError, "^session is closed$"):
            rx.send(b"x")
        with self.assertRaisesRegex(RuntimeError, "^session is closed$"):
            rx.poll(1, 1)

    def test_empty_and_maximum_payloads(self):
        name, tx = self.create(capacity=2, size=1 << 20)
        with Session.open(name) as rx:
            self.assertEqual(tx.send(b""), Status.OK)
            self.assertEqual(rx.receive(), (Status.OK, b""))
            self.assertEqual(tx.try_send(b""), Status.OK)
            self.assertEqual(rx.try_receive(), (Status.OK, b""))
            self.assertEqual(tx.send(b""), Status.OK)
            self.assertEqual(rx.poll(1, 0), (Status.OK, (b"",), 0))
            payload = bytes(range(256)) * 4096
            self.assertEqual(len(payload), 1 << 20)
            self.assertEqual(tx.send(payload), Status.OK)
            self.assertEqual(rx.receive(), (Status.OK, payload))
            self.assertEqual(tx.try_send(payload), Status.OK)
            self.assertEqual(rx.try_receive(), (Status.OK, payload))
            self.assertEqual(tx.send(payload), Status.OK)
            self.assertEqual(rx.poll(1, 1 << 20), (Status.OK, (payload,), 1 << 20))

    def test_budget_too_small_leaves_message(self):
        name, tx = self.create(capacity=2, size=16)
        with Session.open(name) as rx:
            self.assertEqual(tx.send(b"abcdef"), Status.OK)
            self.assertEqual(rx.try_receive(3), (Status.BUDGET_TOO_SMALL, None))
            self.assertEqual(rx.try_stats().queued_frames, 1)
            self.assertEqual(rx.receive(), (Status.OK, b"abcdef"))
            self.assertEqual(tx.send(b"abcdef"), Status.OK)
            self.assertEqual(rx.poll(1, 3).status, Status.BUDGET_TOO_SMALL)
            self.assertEqual(rx.try_receive(), (Status.OK, b"abcdef"))
            self.assertEqual(rx.receive(0), (Status.TIMEOUT, None))
            self.assertEqual(rx.try_receive(), (Status.EMPTY, None))


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("tests require assertions")
    if len(sys.argv) == 5 and sys.argv[1] in ("native", "pipe"):
        python_peer(*sys.argv[1:])
    else:
        PEER = Path(sys.argv.pop(1)).resolve(strict=True)
        print(platform.platform(), sys.version, importlib.metadata.version("shuttle-ipc"), PEER)
        unittest.main(verbosity=2)
