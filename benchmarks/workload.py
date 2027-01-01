"""Instrument a disposable Bloodcast archive for a foreground-free Metal benchmark."""

import argparse
import platform
import re
from pathlib import Path

PAUSE = """
fn acknowledged() -> bool needs { std.sys.Stdio } {
    let buf = std.bytes.Bytes.new()
    let count: Option<u64> = try std.sys.Stdio.read_in(mut buf)
    count is .Some(1u64)
}

fn bench_wait(mut p: PaletteWindow, mut s: State, ms: u64) needs { ui.WindowHost, Native, std.sys.Clock } {
    let end = std.sys.Clock.now() + ms * 1000000u64
    while true {
        Native.turn()
        let now = std.sys.Clock.now()
        if now >= end { break }
        let left = (end - now) / 1000000u64 + 1u64
        s.dirty = false
        let tick = turn_ms(s, false)
        if !p.listen(mut s, if tick < left { tick } else { left }) { break }
    }
}

"""

# What Bloodcast is after a minute out of sight: everything is read, and there is no window. See rest.blood, whose shortcuts and
# menu bar icon would get in the way of the user's own Bloodcast.
RESTS = """
    let rests = std.sys.Env.var("BENCH_RESTS") is .Some(_)
    let quiet = rests
    if rests {
        std.sys.Stdio.eprintln("BC_RESTS")
        if !acknowledged() { return 7u8 }
        for i in 0u64..10u64 {
            Native.turn()
            ui.WindowHost.wait(100u64)
        }
        std.sys.Stdio.eprintln("BC_RESTED")
        if !acknowledged() { return 7u8 }
    }
    let woken = std.sys.Clock.now()
    if rests { WAKE }
"""

WORKLOAD = """
    Native.turn()
    p.show(mut state)
    if !p.submitted { return 4u8 }
    if rests {
        std.sys.Stdio.eprintln("BC_WOKE ${std.sys.Clock.now() - woken}")
        return 0u8
    }
    std.sys.Stdio.eprintln("BC_FIRST")
    p.hide(mut state)
    bench_wait(mut p, mut state, 150u64)
    std.sys.Stdio.eprintln("BC_IDLE_START")
    if !acknowledged() { return 7u8 }
    bench_wait(mut p, mut state, 2000u64)
    std.sys.Stdio.eprintln("BC_IDLE_END")
    if !acknowledged() { return 7u8 }

    let queries = ["n", "no", "not", "c", "cal", "s", "sa", "m", "ma", "t"]
    for i in 0u64..100u64 {
        Native.turn()
        p.submitted = false
        let begin = std.sys.Clock.now()
        p.show(mut state)
        let opened = std.sys.Clock.now() - begin
        if !p.submitted { return 4u8 }
        std.sys.Stdio.eprintln("BC_OPEN $opened")
        Native.turn()
        p.submitted = false
        let start = std.sys.Clock.now()
        update(mut state, .SetQuery(queries[i % queries.len()].clone()))
        p.frame(mut state, true)
        let searched = std.sys.Clock.now() - start
        if !p.submitted || state.results.len() == 0u64 { return 5u8 }
        std.sys.Stdio.eprintln("BC_SEARCH $searched")
        p.hide(mut state)
        if !p.listen(mut state, 0u64) { return 6u8 }
    }
    bench_wait(mut p, mut state, 150u64)
    std.sys.Stdio.eprintln("BC_END")
    if !acknowledged() { return 7u8 }

    // One at a time, as a person opens it: the processor has slept meanwhile and has forgotten everything.
    for i in 0u64..10u64 {
        bench_wait(mut p, mut state, 100u64)
        p.submitted = false
        let begin = std.sys.Clock.now()
        p.show(mut state)
        let opened = std.sys.Clock.now() - begin
        if !p.submitted { return 4u8 }
        std.sys.Stdio.eprintln("BC_ALONE $opened")
        p.hide(mut state)
    }
"""


def tell_frame(source: str) -> str:
    """Let present_check say whether it drew. All else that a revision does for a frame stays, and is measured."""
    found = re.findall(r"^fn present_check\(.*?^}\n", source, re.M | re.S)
    draws = "    if sh.present_offscreen(mut w, kind, true) == 0u64 { s.render_failed = true }\n"
    if len(found) != 1 or found[0].count(draws) != 1 or found[0].count(") needs {") != 1:
        raise SystemExit("Unsupported main.blood: present_check has changed")
    told = found[0].replace(") needs {", ") -> bool needs {")
    told = told.replace(
        draws, "    let drawn = sh.present_offscreen(mut w, kind, true) > 0u64\n"
    )
    return source.replace(found[0], told[: -len("}\n")] + "    drawn\n}\n")


def untinted(source: str) -> str:
    """From macOS 26 on, the dark tint under the palette is a layer of the system's. Without a window the app paints it
    itself, over every pixel, which is most of what a frame costs and which nobody there ever waits for."""
    marker = "    let scrim = if s.native_glass || linux {"
    if source.count(marker) != 1:
        raise SystemExit("Unsupported view.blood: the tint has changed")
    return source.replace(marker, "    let scrim = if s.native_glass || s.headless || linux {")


def tinted_by_macos() -> bool:
    return int((platform.mac_ver()[0] or "0").split(".")[0]) >= 26


def instrumented(source: str, hurries: bool) -> str:
    def once(marker: str) -> int:
        if source.count(marker) != 1:
            raise SystemExit(f"Unsupported main.blood: expected one {marker!r}")
        return source.index(marker)

    # Keep the real opening and rendering paths. A skipped frame is not a fast frame.
    before = source[: once("fn run()")]
    signature = source.splitlines(keepends=True)[before.count("\n")]
    once("struct PaletteWindow {")
    before = before.replace(
        "struct PaletteWindow {", "struct PaletteWindow {\n    submitted: bool = false"
    )
    for kind in ("k", "kind"):
        call = f"present_check(mut s, mut p.sh, mut p.w, {kind})"
        once(call)
        before = before.replace(call, f"p.submitted = {call}")
    before = tell_frame(before)

    # Force the fixture and headless surface. Stop before global shortcut registration.
    setup = """    let headless = true
    let state = State { os: this_os(), now: wall_seconds(), sandbox: true, headless }
    load_fixture(mut state)
"""
    setup += source[
        once("    show_names(mut state.apps, [], state.home)") : once(
            "    state.scanned_at = state.now"
        )
    ]
    # Until 0.1.4 `run` opened the window itself.
    opens = "    let sh = open_window(state, quiet)\n"
    if opens not in source:
        opens = "    let sh = ui.Window.open(WIN_W"
    setup += RESTS.replace("WAKE", "Native.hurry()" if hurries else "")
    # What the loop keeps for itself came right after the window, until the loop got a file of its own.
    ends = "    let unregistered = false\n"
    if ends not in source:
        ends = "    // The settings window, where Bloodcast draws that itself.\n"
    setup += source[once(opens) : once(ends)]
    if "headless { ui.SurfaceMode.Headless {} }" not in source:
        raise SystemExit("Benchmark requires a headless palette")
    cleanup = "    p.sh.close()\n    0u8\n}\n\n"
    entry = source[once("pub fn main()") :]
    return before + PAUSE + signature + setup + WORKLOAD + cleanup + entry


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", nargs="?", type=Path, default=Path.cwd())
    parser.add_argument(
        "--check", action="store_true", help="only see whether main.blood still fits"
    )
    args = parser.parse_args()
    # Until 0.1.4 it was beside package.blood.
    main = next(p for p in (args.archive / "src/app/main.blood", args.archive / "main.blood") if p.exists())
    view = next(p for p in (args.archive / "src/search/view.blood", args.archive / "view.blood") if p.exists())
    rest = next(p for p in (args.archive / "src/app/rest.blood", args.archive / "rest.blood") if p.exists())
    changed = instrumented(main.read_text(), "Native.hurry()" in rest.read_text())
    plain = untinted(view.read_text())
    if not args.check:
        if (args.archive / ".git").exists() or main.is_symlink():
            raise SystemExit("Use an unpacked git archive, never a checkout")
        main.write_text(changed)
        if tinted_by_macos():
            view.write_text(plain)
