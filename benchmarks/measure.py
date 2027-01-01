"""Measure a single instrumented Bloodcast process on macOS."""

import ctypes
import json
import os
import re
import signal
import statistics
import subprocess
import sys
import time

if sys.platform != "darwin":
    sys.exit("This benchmark requires macOS")


class Usage(ctypes.Structure):
    # Darwin rusage_info_v4 (sys/resource.h). CPU counters use Mach ticks.
    _fields_ = [
        ("uuid", ctypes.c_uint8 * 16),
        ("user", ctypes.c_uint64),
        ("system", ctypes.c_uint64),
        ("wakeups", ctypes.c_uint64),
        ("interrupts", ctypes.c_uint64),
        ("pageins", ctypes.c_uint64),
        ("wired", ctypes.c_uint64),
        ("resident", ctypes.c_uint64),
        ("footprint", ctypes.c_uint64),
        ("start", ctypes.c_uint64),
        ("exit", ctypes.c_uint64),
        ("between", ctypes.c_uint64 * 19),
        ("instructions", ctypes.c_uint64),
        ("cycles", ctypes.c_uint64),
        ("rest", ctypes.c_uint64 * 4),
    ]


lib = ctypes.CDLL(None, use_errno=True)
timebase = (ctypes.c_uint32 * 2)()
if lib.mach_timebase_info(ctypes.byref(timebase)) != 0:
    sys.exit("Cannot read Mach timebase")
NS_PER_TICK = timebase[0] / timebase[1]
MIB = 1024**2
# How many different ones workload.py types.
QUERIES = 10
# How often it opens after a pause.
ALONE = 10


def sample(pid):
    usage = Usage()
    if lib.proc_pid_rusage(pid, 4, ctypes.byref(usage)) != 0:
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error))
    if not usage.footprint:
        raise ValueError("Missing physical footprint")
    return time.monotonic_ns(), usage.user + usage.system, usage.footprint, usage.cycles


def leaked(pid):
    """How many KiB nobody can reach any more, by what the system's own tool says."""
    told = subprocess.run(
        ["/usr/bin/leaks", "--nocontext", str(pid)], stdout=subprocess.PIPE, text=True
    ).stdout
    found = re.search(r"(\d+) leaks? for (\d+) total leaked bytes", told)
    if not found:
        raise ValueError("leaks said nothing about the process")
    return int(found[2]) / 1024


def markers(stream):
    for line in stream:
        if not line.startswith(b"BC_"):
            sys.stderr.buffer.write(line)
            continue
        if not line.endswith(b"\n"):
            raise ValueError("Incomplete benchmark marker")
        yield line.decode("ascii").rstrip("\r\n")


def collect(child, started, leaks):
    events = markers(child.stderr)

    def expect(name):
        actual = next(events, None)
        if actual != name:
            raise ValueError(f"Expected {name}, got {actual!r}")

    def checkpoint(name, after=lambda: None):
        expect(name)
        reading = sample(child.pid)
        after()
        child.stdin.write(b"+")
        child.stdin.flush()
        return reading

    expect("BC_FIRST")
    launch_ns = time.monotonic_ns() - started
    start_ns, start_cpu, _, _ = checkpoint("BC_IDLE_START")
    stop_ns, stop_cpu, idle, before = checkpoint("BC_IDLE_END")
    elapsed_ns = stop_ns - start_ns
    if elapsed_ns < 1_000_000_000 or stop_cpu < start_cpu:
        raise ValueError("Invalid idle interval")

    samples = {"BC_OPEN": [], "BC_SEARCH": []}
    for _ in range(100):
        for expected in ("BC_OPEN", "BC_SEARCH"):
            event = next(events, "")
            name, _, ns = event.partition(" ")
            if name != expected or not ns.isdecimal() or int(ns) <= 0:
                raise ValueError(f"Expected {expected} latency, got {event!r}")
            samples[name].append(int(ns))

    lost = []
    _, end_cpu, end, after = checkpoint("BC_END", lambda: leaks and lost.append(leaked(child.pid)))
    samples["BC_ALONE"] = []
    for _ in range(ALONE):
        name, _, ns = next(events, "").partition(" ")
        if name != "BC_ALONE" or not ns.isdecimal() or int(ns) <= 0:
            raise ValueError("Expected an opening after a pause")
        samples["BC_ALONE"].append(int(ns))
    if next(events, None) is not None:
        raise ValueError("Unexpected marker at the end")

    values = {
        "launch_ms": launch_ns / 1e6,
        "idle_cpu_pct": 100 * (stop_cpu - start_cpu) * NS_PER_TICK / elapsed_ns,
        "idle_mib": idle / MIB,
        "end_mib": end / MIB,
        "growth_mib": (end - idle) / MIB,
        # Work instead of time: the same at every clock that macOS gives the processor.
        "round_mcycles": (after - before) / 100 / 1e6,
        # How fast macOS let it run meanwhile.
        "clock_ghz": (after - before) / ((end_cpu - stop_cpu) * NS_PER_TICK),
        "open_alone_ms": statistics.median(samples["BC_ALONE"]) / 1e6,
        # Each query for the first time, when its icons have to be made.
        "search_first_ms": statistics.median(samples["BC_SEARCH"][:QUERIES]) / 1e6,
    }
    if lost:
        values["leaked_kib"] = lost[0]
    for name in ("BC_OPEN", "BC_SEARCH"):
        durations = samples[name]
        key = name[3:].lower()
        values[f"{key}_median_ms"] = statistics.median(durations) / 1e6
        values[f"{key}_p95_ms"] = sorted(durations)[94] / 1e6
    values["cycles_ns"] = samples
    return values


def rested(child):
    """What it takes while it rests without a window, and how long it needs from there to its first picture."""
    events = markers(child.stderr)
    for name in ("BC_RESTS", "BC_RESTED"):
        if next(events, None) != name:
            raise ValueError(f"Expected {name}")
        footprint = sample(child.pid)[2]
        child.stdin.write(b"+")
        child.stdin.flush()
    name, _, ns = next(events, "").partition(" ")
    if name != "BC_WOKE" or not ns.isdecimal():
        raise ValueError("Expected the first picture after a rest")
    return {"rest_mib": footprint / MIB, "rest_open_ms": int(ns) / 1e6}


def timeout(signum, frame):
    raise TimeoutError("Bloodcast benchmark exceeded 60 seconds")


def measure(executable, leaks=True, rests=False):
    signal.signal(signal.SIGALRM, timeout)
    started = time.monotonic_ns()
    with subprocess.Popen(
        # As it starts itself for a rest.
        [os.path.abspath(executable)] + (["--fresh", "benchmark"] if rests else []),
        env={**os.environ, **({"BENCH_RESTS": "1"} if rests else {})},
        stdin=subprocess.PIPE,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
    ) as child:
        signal.alarm(60)
        try:
            values = rested(child) if rests else collect(child, started, leaks)
            _, status, usage = os.wait4(child.pid, 0)
            child.returncode = os.waitstatus_to_exitcode(status)
        finally:
            signal.alarm(0)
            if child.returncode is None:
                child.kill()
                child.wait()
    if child.returncode != 0:
        raise ValueError(f"Bloodcast exited with status {child.returncode}")
    if usage.ru_maxrss <= 0:
        raise ValueError("Missing peak RSS")
    if not rests:
        values["peak_rss_mib"] = usage.ru_maxrss / MIB
    return values


if __name__ == "__main__":
    if sys.argv[2:] not in ([], ["--no-leaks"], ["--rests"]) or len(sys.argv) < 2:
        sys.exit("Usage on macOS: python3 measure.py EXECUTABLE [--no-leaks | --rests]")
    try:
        print(json.dumps(measure(sys.argv[1], len(sys.argv) == 2, "--rests" in sys.argv), sort_keys=True))
    except (OSError, ValueError) as error:
        sys.exit(f"Measurement failed: {error}")
