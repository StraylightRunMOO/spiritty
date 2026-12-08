#!/usr/bin/env python3
"""Linux PTY reproducer for BusyBox CPR/modified-F3 ambiguity.
Run: python3 tools/busybox_cpr_repro.py [--busybox /path/to/busybox]
The legacy spelling is diagnostic; only the padded spelling must work.
"""
import argparse
import fcntl
import os
import platform
import pty
import select
import shutil
import signal
import struct
import termios
import time


def read_until(fd, needle, timeout):
    out = bytearray()
    deadline = time.monotonic() + timeout
    while needle not in out:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([fd], [], [], remaining)[0]:
            break
        chunk = os.read(fd, 65536)
        if not chunk:
            break
        out.extend(chunk)
    return bytes(out)


def trial(busybox, reply):
    pid, fd = pty.fork()
    if pid == 0:
        os.environ.update(TERM="xterm-256color", LANG="C.UTF-8", PS1="test > ")
        os.execv(busybox, [busybox, "ash", "-i"])
    try:
        fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 40, 100, 0, 0))
        prompt = read_until(fd, b"\x1b[6n", 3)
        if b"\x1b[6n" not in prompt:
            raise RuntimeError("BusyBox did not request CPR: " + repr(prompt))
        payload = reply + b"uname -m\r"
        if os.write(fd, payload) != len(payload):
            raise RuntimeError("short PTY write")
        expected = b"\r\n" + platform.machine().encode() + b"\r\n"
        return expected in read_until(fd, expected, 0.5)
    finally:
        try:
            os.kill(pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        os.waitpid(pid, 0)
        os.close(fd)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--busybox", default=shutil.which("busybox"))
    parser.add_argument("--trials", type=int, default=5)
    args = parser.parse_args()
    if not args.busybox or args.trials < 1:
        parser.error("BusyBox and at least one trial are required")
    for col in (3, 5):
        for row in ("1", "01"):
            reply = f"\x1b[{row};{col}R".encode()
            passed = sum(trial(args.busybox, reply) for _ in range(args.trials))
            print(f"{reply!r}: {passed}/{args.trials}", flush=True)
            if row == "01" and passed != args.trials:
                raise SystemExit("padded CPR regression")


if __name__ == "__main__":
    main()
