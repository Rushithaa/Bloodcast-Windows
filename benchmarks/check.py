"""Check an actual benchmark report against its raw durations."""

import json
import math
import sys


def check(report):
    rounds = report["rounds"]
    if rounds < 2 or rounds % 2:
        raise ValueError("unbalanced rounds")
    pair = ["base", "candidate"]
    if report["order"] != [pair, pair[::-1]] * (rounds // 2):
        raise ValueError("unexpected execution order")
    for side in pair:
        rows = report["samples"][side]
        if "slow_rounds" in report and report["slow_rounds"][side] != sum(row["clock_ghz"] < 2.4 for row in rows):
            raise ValueError(f"{side}: wrong number of slow rounds")
        if len(rows) != rounds:
            raise ValueError(f"{side}: missing or extra samples")
        for row in rows:
            for field in ("launch_ms", "idle_mib", "end_mib", "peak_rss_mib"):
                if not math.isfinite(row[field]) or row[field] <= 0:
                    raise ValueError(f"{side}: invalid {field}")
            if not math.isfinite(row["idle_cpu_pct"]) or row["idle_cpu_pct"] < 0:
                raise ValueError(f"{side}: invalid CPU usage")
            # Reports from before these were measured have neither.
            if "leaked_kib" in row:
                if not math.isfinite(row["leaked_kib"]) or row["leaked_kib"] < 0:
                    raise ValueError(f"{side}: invalid leaks")
            if "search_first_ms" in row:
                first = sorted(row["cycles_ns"]["BC_SEARCH"][:10])
                if row["search_first_ms"] != (first[4] + first[5]) / 2e6:
                    raise ValueError(f"{side}: wrong first searches")
            for name in ("open", "search"):
                values = sorted(row["cycles_ns"]["BC_" + name.upper()])
                if len(values) != 100 or not all(
                    isinstance(v, int) and v > 0 for v in values
                ):
                    raise ValueError(f"{side}: invalid {name} cycles")
                if row[name + "_median_ms"] != (values[49] + values[50]) / 2e6:
                    raise ValueError(f"{side}: wrong {name} median")
                if row[name + "_p95_ms"] != values[94] / 1e6:
                    raise ValueError(f"{side}: wrong {name} p95")
            # Nor do older reports have a second start.
            if "later_cycles_ns" in row:
                for name in ("open", "search"):
                    values = sorted(row["later_cycles_ns"]["BC_" + name.upper()])
                    if len(values) != 100 or row[f"later_{name}_p95_ms"] != values[94] / 1e6:
                        raise ValueError(f"{side}: wrong {name} p95 of a later start")
            if not math.isclose(row["growth_mib"], row["end_mib"] - row["idle_mib"]):
                raise ValueError(f"{side}: wrong footprint change")
        for key in rows[0].keys() - {"cycles_ns", "later_cycles_ns"}:
            # Leaks are counted in the first two rounds only.
            values = sorted(row[key] for row in rows if key in row)
            mid = len(values) // 2
            expected = (values[mid - 1] + values[mid]) / 2
            if not math.isfinite(expected) or report["median"][side][key] != expected:
                raise ValueError(f"{side}: wrong {key} summary")
    for key, base in report["median"]["base"].items():
        if report["delta"][key] != report["median"]["candidate"][key] - base:
            raise ValueError(f"wrong {key} difference")


if __name__ == "__main__":
    try:
        report = json.load(sys.stdin)
        check(report)
    except (KeyError, TypeError, ValueError) as error:
        sys.exit(f"Invalid report: {error}")
    slow = report.get("slow_rounds")
    if slow:
        print(f"Rounds at a low clock: {slow['base']} of the base, {slow['candidate']} of the candidate")
        if abs(slow["base"] - slow["candidate"]) > report["rounds"] // 5:
            print("That is not alike: compare round_mcycles, and measure the times again")
    print("Verified cycles, medians, p95 and differences")
