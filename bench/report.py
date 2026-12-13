"""Summarize one or more niwa_timed result files, in bench/48.usi order."""
import argparse
from pathlib import Path
from statistics import mean

HERE = Path(__file__).resolve().parent


def summarize(path, reference):
    rows = path.read_text().splitlines()
    if len(rows) != len(reference):
        raise ValueError(f"{path}: expected {len(reference)} positions, got {len(rows)}")
    rates, depths, elapsed, matches = [], [], [], 0
    for index, (row, expected) in enumerate(zip(rows, reference), 1):
        fields = row.split()
        if len(fields) < 12:
            raise ValueError(f"{path}:{index}: missing principal variation")
        us, finish, depth, seldepth, _, mate, nodes, quiet, *_ = map(int, fields[:11])
        if (us <= 0 or min(finish, depth, nodes, quiet) < 0 or depth > seldepth
                or (mate and abs(mate) != len(fields) - 11)):
            raise ValueError(f"{path}:{index}: invalid search statistics")
        elapsed.append(us)
        rates.append((nodes + quiet) * 1_000_000 / us)
        depths.append(depth)
        matches += fields[11] == expected
    print(f"{path.name}  n={len(rows)}  mean NPS={mean(rates):,.2f}  "
          f"depth={mean(depths):.2f}  max ms={max(elapsed)/1000:.3f}  "
          f"same move={matches}/{len(rows)}")


if __name__ == "__main__":
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("files", type=Path, nargs="*")
    reference = (HERE / "reference.txt").read_text().splitlines()
    if len(reference) != 48 or len((HERE / "48.usi").read_text().splitlines()) != 48:
        args.error("expected 48 reference moves and input positions")
    for path in args.parse_args().files or sorted((HERE / "results").glob("build-*.txt")):
        summarize(path, reference)
