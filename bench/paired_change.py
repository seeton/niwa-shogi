"""Compare two engine revisions on exactly the same paired openings."""
import argparse
import random
from pathlib import Path
from statistics import mean, quantiles
from match_stats import parse_games, RESAMPLES, SEED


def load(path):
    lines = path.read_text().splitlines()
    games = parse_games(lines)
    openings = []
    for line in lines[::2]:
        fields = line.split()
        openings.append(fields[4:4 + int(fields[3])])
    scores = [(a.halfpoints + b.halfpoints) / 4 for a, b in zip(games[::2], games[1::2])]
    return openings, scores


def compare(before, after):
    openings, base = load(before)
    other, current = load(after)
    if openings != other:
        raise ValueError("different opening sequence or order")
    changes = [b-a for a, b in zip(base, current)]
    print(f"pairs={len(changes)} improved={sum(x > 0 for x in changes)} "
          f"unchanged={changes.count(0)} declined={sum(x < 0 for x in changes)}")
    rng = random.Random(SEED)
    totals = [sum(rng.choices(changes, k=len(changes))) for _ in range(RESAMPLES)]
    cuts = quantiles(totals, n=40, method="inclusive")
    print(f"score={100*mean(base):.2f}% -> {100*mean(current):.2f}%  "
          f"diff={100*mean(changes):+.2f}pp  95% paired bootstrap interval "
          f"[{100*cuts[0]/len(changes):+.2f}, {100*cuts[-1]/len(changes):+.2f}]pp")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    args = parser.parse_args()
    compare(args.before, args.after)
