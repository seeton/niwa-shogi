"""Verify four USI match shards and print 50 pairs in frozen opening order."""
import argparse
import hashlib
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def check(ok, what):
    if not ok:
        raise ValueError(what)


def load(root, shard, openings, shared):
    folder = root / f"shard-{shard}"
    meta = json.loads((folder / "inputs.json").read_text())
    check(meta.pop("shard") == shard, "wrong shard index")
    check(meta.pop("openings") == openings[shard::4], "opening list changed")
    check(meta["playMs"] == 100 and meta["maxPlies"] == 200, "wrong time or ply limit")
    check(hashlib.sha256((HERE / "match.cjs").read_bytes()).hexdigest() == meta["script"],
          "runner changed since the trial")
    if not shared:
        shared.update(meta)
    check(meta == shared, "shards differ in engines, environment, or options")
    for side in ("K", "Y"):
        status = (folder / f"{side}-status.txt").read_text()
        check("nn.bin" in status and "progress.bin" in status and status.endswith("readyok\n")
              and "fallback" not in status.lower() and "error" not in status.lower(),
              "missing weights or failed engine startup")
    records = (folder / "match100.jsonl").read_text().splitlines()
    check(len(records) == len(openings[shard::4])*2, f"shard {shard} incomplete")
    return [json.loads(row) for row in records]


def merge(root):
    openings = (HERE / "openings-50.usi").read_text().splitlines()
    check(len(openings) == len(set(openings)) == 50, "expected 50 distinct openings")
    shared = {}
    shards = [load(root, i, openings, shared) for i in range(4)]
    timings = [[], []]
    lines = []
    for index, opening in enumerate(openings):
        start = opening.split()
        for reverse in range(2):
            local = (index // 4)*2 + reverse
            game = shards[index % 4][local]
            black, winner, reason = game["first"], game["winner"], game["reason"]
            moves = game["history"]
            check(game["id"] == local and black == "YK"[reverse], "wrong game or side")
            check(moves[:len(start)] == start and len(moves) <= len(start)+200, "invalid opening or length")
            check(winner in ("Y", "K", "-") and reason in
                  ("resign", "win", "repetition", "perpetual-check", "limit"), "unexpected result")
            replies = int(reason in ("win", "resign"))
            if replies:
                check(game["tail"][-1]["move"] == reason, "missing terminal command")
            for side in range(2):
                times = game["times"][side]
                expected = sum((ply + reverse) % 2 == side
                               for ply in range(len(start), len(moves)+replies))
                check(len(times) == expected and all(isinstance(t, int) and t > 0 for t in times),
                      "inconsistent timing record")
                timings[side].extend(times)
            lines.append(" ".join([black, winner, reason, str(len(start)), *moves]))
    for side, times in zip("YK", timings):
        times.sort()
        n = len(times)
        print(f"{side} moves={n} ms median={times[n//2]} p95={times[int(n*.95)]} max={times[-1]}",
              file=sys.stderr)
    return lines


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    print("\n".join(merge(parser.parse_args().root)))
