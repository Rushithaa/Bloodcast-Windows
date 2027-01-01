"""Compare two trusted Bloodcast commits on the same Mac."""

import argparse
import hashlib
import json
import os
import platform
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

from workload import tinted_by_macos

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent


def run(*args, cwd=ROOT, env=None):
    return subprocess.run(
        args, check=True, cwd=cwd, env=env, stdout=subprocess.PIPE, text=True
    ).stdout.strip()


def build(parent, name, revision):
    print(f"Building {name} {revision[:10]}", file=sys.stderr, flush=True)
    tree = parent / name
    tree.mkdir()
    archive = parent / f"{name}.tar"
    run("git", "archive", "-o", archive, revision)
    run("tar", "-xf", archive, cwd=tree)
    run(sys.executable, "-B", HERE / "workload.py", cwd=tree)
    # As scripts/make-app.sh does, but without the Intel half, which takes the longest and is not measured.
    env = {**os.environ, "MACOSX_DEPLOYMENT_TARGET": "15.0"}
    run("blood", "pkg", "fetch", cwd=tree)
    run("blood", "build", "--release", "--opt", "s", cwd=tree, env=env)
    return tree / "bloodcast"


# What is measured again at a later start, which finds what the first one kept.
LATER = ("launch_ms", "open_alone_ms", "open_p95_ms", "search_p95_ms", "idle_mib", "round_mcycles")


# `leaks` takes half of the time of a round, and always finds the same.
LEAK_ROUNDS = 2
# Below this macOS had the processor at a low clock. Its fast cores do 3.2 GHz or more.
SLOW_GHZ = 2.4


def measure(binary, home, leaks):
    home.mkdir()
    env = {
        **os.environ,
        "HOME": str(home),
        "CFFIXED_USER_HOME": str(home),
        "BLOODCAST_HEADLESS": "1",
        "BLOODCAST_VERIFY_DIR": str(home),
    }

    def start(*how):
        return json.loads(run(sys.executable, "-B", HERE / "measure.py", binary, *how, env=env))

    first, later = start(*([] if leaks else ["--no-leaks"])), start("--no-leaks")
    return {**first, **start("--rests"), **{f"later_{key}": later[key] for key in LATER}, "later_cycles_ns": later["cycles_ns"]}


def benchmark(args, parent):
    commits = {
        name: run("git", "rev-parse", "--verify", "--end-of-options", ref + "^{commit}")
        for name, ref in [("base", args.base), ("candidate", args.candidate)]
    }
    binaries = {}
    for name, rev in commits.items():
        # The same commit on both sides is the same build.
        same = commits["base"] == rev and binaries.get("base")
        binaries[name] = same or build(parent, name, rev)
    samples = {name: [] for name in commits}
    order = []
    for i in range(args.rounds + 1):
        names = list(commits) if i % 2 else list(reversed(commits))
        if i:
            order.append(names)
        for name in names:
            print(i or "warmup", name, file=sys.stderr, flush=True)
            row = measure(binaries[name], parent / f"home-{i}-{name}", 0 < i <= LEAK_ROUNDS)
            if i:
                samples[name].append(row)

    medians = {
        name: {
            key: statistics.median(row[key] for row in rows if key in row)
            for key in rows[0]
            if not key.endswith("cycles_ns")
        }
        for name, rows in samples.items()
    }
    return {
        "commits": commits,
        "workload": hashlib.sha256(
            b"".join(
                (HERE / f).read_bytes() for f in ("run.py", "workload.py", "measure.py")
            )
        ).hexdigest(),
        "hardware": run("sysctl", "-n", "machdep.cpu.brand_string"),
        "macos": platform.mac_ver()[0],
        "blood": run("blood", "--version"),
        # Reports with and without it cannot be compared.
        "tint": "macos" if tinted_by_macos() else "painted",
        "rounds": args.rounds,
        "median": medians,
        "delta": {
            key: value - medians["base"][key]
            for key, value in medians["candidate"].items()
        },
        # Times of one side with more of them than the other say nothing. `round_mcycles` still does.
        "slow_rounds": {
            name: sum(row["clock_ghz"] < SLOW_GHZ for row in rows)
            for name, rows in samples.items()
        },
        "samples": samples,
        "order": order,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", default=os.environ.get("BENCH_BASE", "HEAD"))
    parser.add_argument(
        "--candidate", default=os.environ.get("BENCH_CANDIDATE", "HEAD")
    )
    parser.add_argument(
        "--rounds", type=int, default=os.environ.get("BENCH_ROUNDS", "10")
    )
    args = parser.parse_args()
    if args.rounds < 2 or args.rounds % 2:
        parser.error("--rounds must be positive and even to balance launch order")
    if sys.platform != "darwin":
        parser.error("requires macOS")
    with tempfile.TemporaryDirectory(prefix="bloodcast-bench-") as tmp:
        print(json.dumps(benchmark(args, Path(tmp)), indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
