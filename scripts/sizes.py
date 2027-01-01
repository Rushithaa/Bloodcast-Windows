"""Keep the largest files and functions from growing.

    python3 scripts/sizes.py          say what is larger than it may be
    python3 scripts/sizes.py lower    write down what has become smaller

A file may have 1000 lines and a function 120. What was larger already is in `sizes.txt` with the size it has, and
may only shrink. To let something grow after all, raise its number there by hand, so that it shows in the change.
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
KNOWN = ROOT / "scripts" / "sizes.txt"
FILE_LINES = 1000
FUNCTION_LINES = 120


def functions(lines):
    """The name and length of each function at the start of a line."""
    for start, line in enumerate(lines):
        found = re.match(r"(?:(?:pub|priv) )*fn ([\w.]+)", line)
        if not found:
            continue
        end = start + 1
        while end < len(lines) and (not lines[end].strip() or lines[end][0] in " \t)"):
            end += 1
        if end < len(lines) and lines[end].startswith("}"):
            yield found[1], end - start + 1
        else:
            yield found[1], 1


def measure():
    sizes = {}
    sources = [*(p for p in (ROOT / "src").rglob("*.blood") if not p.stem.endswith("_data")), *(ROOT / "native").rglob("*.[cmh]")]
    for path in sorted(sources):
        name = path.relative_to(ROOT).as_posix()
        lines = path.read_text(encoding="utf-8").splitlines()
        sizes[name] = (len(lines), FILE_LINES)
        if path.suffix == ".blood":
            for function, length in functions(lines):
                sizes[f"{name}:{function}"] = (length, FUNCTION_LINES)
    return sizes


def known():
    if not KNOWN.exists():
        return {}
    rows = (line.split() for line in KNOWN.read_text(encoding="utf-8").splitlines())
    return {name: int(size) for size, name in rows}


def main():
    sizes, allowed = measure(), known()
    if sys.argv[1:] == ["lower"]:
        kept = {n: min(allowed[n], sizes[n][0]) for n in allowed if n in sizes and sizes[n][0] > sizes[n][1]}
        rows = sorted(kept.items(), key=lambda row: (-row[1], row[0]))
        KNOWN.write_text("".join(f"{size} {name}\n" for name, size in rows), encoding="utf-8")
        return 0
    if sys.argv[1:]:
        print(__doc__, file=sys.stderr)
        return 2
    grown = [(n, s, allowed.get(n, most)) for n, (s, most) in sizes.items() if s > allowed.get(n, most)]
    for name, size, most in grown:
        print(f"{name} has {size} lines and may have {most}. Move something out of it.")
    if grown:
        return 1
    print(f"ok: nothing grew, {len(allowed)} are still larger than they should be")
    return 0


if __name__ == "__main__":
    sys.exit(main())
