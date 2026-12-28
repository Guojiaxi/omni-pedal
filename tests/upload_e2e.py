#!/usr/bin/env python3
"""Runs omni against omni-sim, both as built, in a temporary directory.

usage: upload_e2e.py [build directory]
"""

import os
import select
import signal
import subprocess
import sys
import tempfile
import time
import tty
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build"))
CRUNCHY = os.path.join(ROOT, "examples", "crunchy-echo.json")
SLAPBACK = os.path.join(ROOT, "examples", "slapback.json")

failures = []


def check(condition, what, output=""):
    if not condition:
        failures.append(what)
        print(f"FAILED: {what}\n{output}")


class Sim:
    """One run of omni-sim. Leaving the block always stops it."""

    def __init__(self, directory, *options):
        self.link = os.path.join(directory, "link")
        self.log_path = os.path.join(directory, "sim.log")
        with open(self.log_path, "w") as log:
            self.process = subprocess.Popen(
                [os.path.join(BUILD, "omni-sim"), "--link", self.link,
                 "--save", os.path.join(directory, "save.bin"), *options],
                cwd=directory, stdout=log, stderr=subprocess.STDOUT)

    def __enter__(self):
        try:
            self.wait_for("ready:")
        except BaseException:
            self.stop(signal.SIGKILL)
            raise
        return self

    def __exit__(self, *_):
        self.stop()

    def log(self):
        with open(self.log_path) as log:
            return log.read()

    def wait_for(self, text):
        deadline = time.monotonic() + 20
        while text not in self.log():
            if self.process.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError(f"omni-sim never said {text!r}:\n{self.log()}")
            time.sleep(0.01)

    def stop(self, how=signal.SIGINT):
        if self.process.poll() is None:
            self.process.send_signal(how)
            try:
                self.process.wait(10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait()
                check(False, "omni-sim stops when asked", self.log())


def omni(*arguments, link=None):
    command = [os.path.join(BUILD, "omni"), *arguments]
    if link:
        command += ["--link", link]
    done = subprocess.run(command, capture_output=True, text=True, timeout=30, cwd=ROOT)
    return done.returncode, done.stdout + done.stderr


def expect(result, code, *texts):
    status, output = result
    check(status == code, f"exit {code} expected, not {status}", output)
    for text in texts:
        check(text in output, f"output holds {text!r}", output)


def write(directory, name, text):
    path = os.path.join(directory, name)
    with open(path, "w") as file:
        file.write(text)
    return path


def message(kind, number, contents):
    """A message laid out as in docs/messages.md."""
    body = (bytes([1, kind]) + number.to_bytes(2, "little")
            + len(contents).to_bytes(2, "little") + contents)
    return bytes([0xF5, 0x4F, 0x4D, 0xF6]) + body + zlib.crc32(body).to_bytes(4, "little")


def exchange(link, data, reply_size):
    """Sends bytes as they are, and returns what comes back."""
    port = os.open(link, os.O_RDWR | os.O_NOCTTY)
    try:
        os.write(port, data)
        reply = b""
        deadline = time.monotonic() + 5
        while len(reply) < reply_size and time.monotonic() < deadline:
            if select.select([port], [], [], 0.1)[0]:
                reply += os.read(port, 4096)
        return reply
    finally:
        os.close(port)


def main_cases(directory):
    bad = write(directory, "bad.json", '{\n  "version": 2\n}\n')
    with Sim(directory) as sim:
        link = sim.link
        expect(omni("status", link=link), 0, "No Config is active: none was ever saved",
               "Footswitch: Bypassed", "9 V supply: present")
        expect(omni("upload", CRUNCHY, link=link), 0, 'Saved. Omni is playing "Crunchy echo"',
               "drive  gain 0.7  tone 0.4  level_db -6", "time_ms 350  feedback 0.3  mix 0.4")
        expect(omni("status", link=link), 0, 'Active Config (saved): "Crunchy echo"')

        # A rejection, word for word as omni-render gives it.
        status, output = omni("upload", bad, link=link)
        check(status == 1 and output == f"{bad}:2:14: the version is not 1 (key \"version\")\n",
              "a rejection gives the line and column", output)
        render = subprocess.run([os.path.join(BUILD, "omni-render"), bad, "in.wav", "out.wav"],
                                capture_output=True, text=True, cwd=directory, timeout=30)
        check(render.stderr == output, "omni and omni-render agree", render.stderr)
        big = write(directory, "big.json", " " * 5000)
        expect(omni("upload", big, link=link), 1, f"{big}:1:1: the Config is larger than 4 KB")
        huge = write(directory, "huge.json", " " * 65536)
        expect(omni("upload", huge, link=link), 1, "larger than 65535 bytes")
        expect(omni("status", link=link), 0, 'Active Config (saved): "Crunchy echo"')

        # A wrong checksum, then a message that stops partway.
        wrong = message(1, 7, b"{}")[:-1] + b"\x00"
        check(exchange(link, wrong, 15) == message(0x84, 7, b"\x01"), "a damaged message")
        started = time.monotonic()
        stalled = exchange(link, message(1, 8, b"{}")[:12], 15)
        check(stalled == message(0x84, 8, b"\x02"), "a stalled message", repr(stalled))
        check(time.monotonic() - started >= 0.9, "a stall takes a second")

        os.environ["OMNI_LINK"] = link
        expect(omni("status"), 0, "Crunchy echo")
        del os.environ["OMNI_LINK"]
    check(not os.path.lexists(link), "SIGINT removes the link")

    with Sim(directory, "--engaged") as sim:
        expect(omni("status", link=sim.link), 0, 'Active Config (saved): "Crunchy echo"',
               "Footswitch: Engaged")
        sim.stop(signal.SIGTERM)
        check(not os.path.lexists(sim.link), "SIGTERM removes the link")
    with Sim(directory, "--engaged", "--no-9v") as sim:
        expect(omni("status", link=sim.link), 0, "Footswitch: Bypassed", "9 V supply: missing")
    with Sim(directory, "--skip-saved") as sim:
        expect(omni("status", link=sim.link), 0, "skipped after repeated resets")


def saving_cases(directory):
    with Sim(directory) as sim:
        expect(omni("upload", CRUNCHY, link=sim.link), 0, "Saved.")
    with Sim(directory, "--fail-saves") as sim:
        expect(omni("upload", SLAPBACK, link=sim.link), 1, "NOT SAVED", "Clean slapback")
        expect(omni("status", link=sim.link), 0, 'Active Config (not saved): "Clean slapback"')
    with Sim(directory) as sim:
        expect(omni("status", link=sim.link), 0, 'Active Config (saved): "Crunchy echo"')

    # Power lost in the middle of a save.
    with Sim(directory, "--slow-saves", "20000") as sim:
        client = subprocess.Popen(
            [os.path.join(BUILD, "omni"), "upload", SLAPBACK, "--link", sim.link],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        try:
            sim.wait_for("saving to slot")
            time.sleep(0.5)
            sim.stop(signal.SIGKILL)
            expect((client.wait(30), client.stdout.read()), 1, "no reply within 5 s",
                   "Run `omni status`")
        finally:
            client.kill()
            client.wait()
        check(os.path.islink(sim.link), "a killed omni-sim leaves its link")
    with Sim(directory) as sim:  # Replaces the stale link.
        expect(omni("status", link=sim.link), 0, 'Active Config (saved): "Crunchy echo"')

    second = os.path.join(directory, "second")
    with Sim(directory, "--slow-saves", "1500", "--second-link", second) as sim:
        client = subprocess.Popen(
            [os.path.join(BUILD, "omni"), "upload", SLAPBACK, "--link", sim.link],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        try:
            sim.wait_for("saving to slot")
            expect(omni("upload", CRUNCHY, link=second), 1, "busy with another Upload")
            expect(omni("status", link=second), 0, 'Active Config (not saved): "Clean slapback"')
            expect((client.wait(30), client.stdout.read()), 0, 'Saved. Omni is playing "Clean')
        finally:
            client.kill()
            client.wait()
    check(not os.path.lexists(second), "the second link is removed too")


def link_cases(directory):
    # A port that nothing answers on.
    master, device = os.openpty()
    try:
        tty.setraw(device)
        started = time.monotonic()
        expect(omni("status", link=os.ttyname(device)), 1, "no reply within 5 s")
        check(4.5 < time.monotonic() - started < 15, "the wait is about 5 s")
    finally:
        os.close(master)
        os.close(device)
    missing = os.path.join(directory, "nothing-here")
    expect(omni("status", link=missing), 1, "cannot open", f"build/omni-sim --link {missing}")

    precious = write(directory, "link", "precious")
    refused = subprocess.run([os.path.join(BUILD, "omni-sim"), "--link", precious],
                             capture_output=True, text=True, timeout=20, cwd=directory)
    check(refused.returncode == 1 and "is not a symbolic link" in refused.stderr,
          "omni-sim refuses to overwrite a file", refused.stderr)
    with open(precious) as file:
        check(file.read() == "precious", "the file is untouched")


for cases in (main_cases, saving_cases, link_cases):
    with tempfile.TemporaryDirectory() as directory:
        cases(directory)
print(f"end to end: {len(failures)} failed checks")
sys.exit(1 if failures else 0)
