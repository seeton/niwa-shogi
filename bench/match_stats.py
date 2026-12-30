"""Summarize K's results in a paired games.usi file (Y first, then K first).

Checks the records and exact opening sequences. Use the replay test separately
to check move legality and final positions.
"""
import argparse
import random
import re
from decimal import Decimal, ROUND_HALF_UP
from pathlib import Path
from statistics import quantiles
from typing import NamedTuple

SEED = 20261213
RESAMPLES = 5000
MAX_PLIES = 200  # Excludes the supplied opening, as in match.cjs.
MOVE = re.compile(r"[1-9][a-i][1-9][a-i]\+?|[PLNSGBR]\*[1-9][a-i]")


class Game(NamedTuple):
    winner: str
    reason: str

    @property
    def halfpoints(self):
        return {"K": 2, "-": 1, "Y": 0}[self.winner]


def parse_games(rows):
    games = []
    seen = set()
    for number, row in enumerate(rows, 1):
        fields = row.split()
        if len(fields) < 5:
            raise ValueError(f"line {number}: missing header or moves")
        first, winner, reason, length, *moves = fields
        expected = "Y" if number % 2 else "K"
        if first != expected:
            raise ValueError(f"line {number}: expected {expected} as first player")
        if reason not in ("resign", "win", "mate", "perpetual-check", "repetition", "limit"):
            raise ValueError(f"line {number}: unexpected ending {reason!r}")
        draw = reason in ("repetition", "limit")
        if winner not in ("K", "Y", "-") or (winner == "-") != draw:
            raise ValueError(f"line {number}: invalid winner for {reason}")
        to_move = first if len(moves) % 2 == 0 else ("Y" if first == "K" else "K")
        if reason in ("resign", "mate", "win") and (winner == to_move) != (reason == "win"):
            raise ValueError(f"line {number}: winner contradicts side to move")
        if not re.fullmatch(r"[0-9]+", length) or not 0 < int(length) <= len(moves):
            raise ValueError(f"line {number}: invalid opening length")
        plies = len(moves) - int(length)
        if plies > MAX_PLIES or (reason in ("limit", "mate") and plies != MAX_PLIES):
            raise ValueError(f"line {number}: invalid game length for {reason}")
        for move in moves:
            if not MOVE.fullmatch(move) or move[:2] == move[2:4]:
                raise ValueError(f"line {number}: invalid USI move {move!r}")
        opening = tuple(moves[:int(length)])
        if first == "Y":
            if opening in seen:
                raise ValueError(f"line {number}: duplicate opening")
            seen.add(opening)
            previous = opening
        elif opening != previous:
            raise ValueError(f"line {number}: openings in pair do not match")
        games.append(Game(winner, reason))
    if not games or len(games) % 2:
        raise ValueError(f"expected complete game pairs, got {len(games)} games")
    return games


def percent(points, maximum):
    value = Decimal(str(points)) * 100 / maximum
    return f"{value.quantize(Decimal('0.01'), rounding=ROUND_HALF_UP)}%"


def breakdown(label, games):
    wins = sum(g.winner == "K" for g in games)
    losses = sum(g.winner == "Y" for g in games)
    repetitions = sum(g.reason == "repetition" for g in games)
    limits = sum(g.reason == "limit" for g in games)
    score = percent(sum(g.halfpoints for g in games), 2 * len(games))
    print(f"{label:8} games={len(games)} wins={wins} losses={losses} "
          f"draws={repetitions + limits} repetition={repetitions} limit={limits} score={score}")


def summarize(games):
    second, first = games[::2], games[1::2]
    breakdown("K total", games)
    breakdown("K first", first)
    breakdown("K second", second)

    # One independent observation per opening. Keep both colors together,
    # and sort so a different order of finished pairs gives the same interval.
    pairs = sorted(a.halfpoints + b.halfpoints for a, b in zip(second, first))
    n = len(pairs)
    print(f"K pairs={n} ahead={sum(x > 2 for x in pairs)} "
          f"behind={sum(x < 2 for x in pairs)} tied={pairs.count(2)}")
    rng = random.Random(SEED)
    totals = [sum(rng.choices(pairs, k=n)) for _ in range(RESAMPLES)]
    cuts = quantiles(totals, n=40, method="inclusive")  # 2.5th and 97.5th percentiles
    print(f"K score 95% paired bootstrap percentile interval "
          f"[{percent(cuts[0], 4 * n)}, {percent(cuts[-1], 4 * n)}] "
          f"resamples={RESAMPLES} seed={SEED}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("file", type=Path)
    parser.add_argument("--expected-pairs", type=int, help="reject an incomplete match")
    args = parser.parse_args()
    try:
        games = parse_games(args.file.read_text(encoding="utf-8-sig").splitlines())
    except (ValueError, OSError) as error:
        parser.error(f"{args.file}: {error}")
    if args.expected_pairs is not None and len(games) != 2 * args.expected_pairs:
        parser.error(f"expected {args.expected_pairs} pairs, got {len(games) // 2}")
    summarize(games)
