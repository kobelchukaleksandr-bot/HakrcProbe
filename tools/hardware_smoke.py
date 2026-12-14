#!/usr/bin/env python3
"""HakrcProbe hardware smoke test (run on the host attached to the probe).

Checks over USB CDC:
  1. shell answers `version` / `lsmod` (swd + jtag modules present)
  2. `swdstat reset` zeroes the transport counters
  3. `mod start swd` connects to the target, RSP `?` -> S05,
     a memory read at 0x08000000 succeeds, detach `D` returns OK
  4. shell is responsive again afterwards

Usage:  python3 tools/hardware_smoke.py [--port /dev/ttyACM0] [--skip-swd]
Exit code 0 = PASS, 1 = FAIL. Requires pyserial.
"""
import argparse
import glob
import os
import select
import serial
import sys
import termios
import time


class Probe:
    def __init__(self, port):
        self.s = serial.Serial(port, 115200, timeout=0.2)
        a = termios.tcgetattr(self.s.fd)
        a[3] = a[3] & ~termios.ECHO & ~termios.ECHONL
        termios.tcsetattr(self.s.fd, termios.TCSANOW, a)
        self.rx = bytearray()
        time.sleep(0.4)
        self.drain()

    def fill(self, timeout=0.5):
        r, _, _ = select.select([self.s.fd], [], [], timeout)
        if r:
            b = os.read(self.s.fd, 65536)
            if b:
                self.rx.extend(b)
                return True
        return False

    def drain(self):
        end = time.time() + 0.8
        while time.time() < end:
            if self.fill(0.3):
                end = time.time() + 0.8
        out = bytes(self.rx)
        self.rx.clear()
        return out

    def shell(self, cmd, wait=0.9):
        if isinstance(cmd, str):
            cmd = cmd.encode()
        self.s.write(cmd)
        time.sleep(wait)
        return self.drain().decode(errors="replace")

    def rsp(self, payload, timeout=20):
        if isinstance(payload, str):
            payload = payload.encode()
        cs = sum(payload) & 0xFF
        self.s.write(b"$" + payload + f"#{cs:02x}".encode())
        end = time.time() + timeout
        while time.time() < end:
            i = self.rx.find(b"$")
            if i >= 0:
                j = self.rx.find(b"#", i)
                if j >= 0 and len(self.rx) >= j + 3:
                    out = bytes(self.rx[i + 1:j])
                    del self.rx[:j + 3]
                    self.s.write(b"+")
                    return out
            self.fill(0.5)
        raise RuntimeError(f"RSP timeout for {payload!r}")

    def close(self):
        self.s.close()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None)
    ap.add_argument("--skip-swd", action="store_true")
    args = ap.parse_args()

    port = args.port or sorted(glob.glob("/dev/ttyACM*"))[-1]
    print(f"port: {port}")
    p = Probe(port)
    failures = []

    def check(name, cond, extra=""):
        print(("PASS " if cond else "FAIL ") + name + (f"  {extra}" if extra else ""))
        if not cond:
            failures.append(name)

    try:
        p.s.write(b"\r\n")
        time.sleep(0.6)
        p.drain()
        out = p.shell("version\r\n")
        check("shell version", "HakrcProbe_OS" in out, out.splitlines()[1] if len(out.splitlines()) > 1 else "")
        out = p.shell("lsmod\r\n")
        check("modules swd+jtag", "swd" in out and "jtag" in out)
        out = p.shell("swdstat reset\r\n")
        check("swdstat reset", "ok=0" in out)

        if not args.skip_swd:
            out = p.shell("mod start swd\r\n", wait=1.5)
            check("swd connect", "DPIDR=" in out)
            r = p.rsp("?")
            check("rsp ?", r == b"S05", repr(r))
            r = p.rsp("m8000000,4")
            check("rsp read vectors", len(r) == 8, repr(r))
            r = p.rsp("D")
            check("rsp detach", r == b"OK")
            time.sleep(0.8)
            p.drain()
            out = p.shell("swdstat\r\n")
            check("swdstat after", "ok=" in out and "parity/invalid=0" in out, out.strip().splitlines()[-1] if out.strip() else "")
    except Exception as e:  # noqa: BLE001
        print(f"ERROR: {e!r}")
        failures.append(str(e))
    finally:
        p.close()

    print("RESULT:", "PASS" if not failures else f"FAIL ({failures})")
    return 0 if not failures else 1


if __name__ == "__main__":
    sys.exit(main())
