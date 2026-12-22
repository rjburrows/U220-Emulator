"""Compare matched U-220 release-benchmark runs. Use the same machine and ROMs."""
import argparse
import csv
import math
from pathlib import Path
from statistics import median


def read(path):
    with Path(path).open(encoding="utf-8") as stream:
        rows = csv.DictReader(line for line in stream if not line.startswith("PASS:"))
        result = {}
        for row in rows:
            key = tuple(row[k] for k in ("instances", "rate", "block", "workload", "editors"))
            if key in result:
                raise ValueError(f"Duplicate case {key}")
            values = [float(row[k]) for k in ("blocks", "wall_us", "cpu_us", "rss_bytes", "late", "peak")]
            blocks, wall, cpu, rss, late, peak = values
            if (not all(math.isfinite(n) for n in values) or min(blocks, wall, cpu) <= 0
                    or not 0 <= late <= blocks or rss < 0 or (key[3] != "idle" and peak <= 0)):
                raise ValueError(f"Invalid measurement {key}")
            result[key] = values
    expected = {(str(n), str(rate), str(size), "piano", "0")
                for n in (1, 4, 8, 16) for rate in (44100, 48000, 96000)
                for size in (64, 128, 256, 512)}
    for n in (1, 4, 8, 16):
        for label in ("idle", "dense", "rhythm", "piano", "P38"):
            expected.add((str(n), "48000", "256", label, str(n if label == "piano" else 0)))
    if set(result) != expected:
        raise ValueError("Missing or unexpected benchmark cases")
    return result


def compare(before, after):
    changes = []
    for key, reference in before[0].items():
        samples = [run[key] for run in before + after]
        if any(row[0] != reference[0] or not math.isclose(row[5], reference[5], abs_tol=1e-5)
               for row in samples):
            raise ValueError(f"Block count or audio peak changed for {key}")
        def metric(group, i):
            return median(run[key][i] for run in group)
        changes.append((key, metric(after, 2) / metric(before, 2) - 1,
                        metric(after, 3) - metric(before, 3), metric(before, 4), metric(after, 4)))
    return changes


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for side in ("before", "after"):
        parser.add_argument("--" + side, nargs="+", required=True, type=read)
    args = parser.parse_args()
    result = compare(args.before, args.after)
    print(f"{len(result)} cases. Median CPU change {median(row[1] for row in result):+.1%}")
    print("Largest resident increase (MiB)", round(max(row[2] for row in result) / 2**20, 2))
    print("Review CPU increases above 10%, resident increases above 8 MiB or new late blocks")
    for key, cpu, memory, old, new in result:
        if cpu > .10 or memory > 8 * 2**20 or (not old and new):
            print(*key, f"CPU {cpu:+.1%}, RSS {memory/2**20:+.2f} MiB, late {old:g} -> {new:g}")
