"""Verify four USI match shards and print 50 pairs in frozen opening order."""
import argparse
import hashlib
import json
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TIME_CONTROLS = (100, 140, 1400)
# Only this fixed-budget runner produced the archived build-11/22 records.
LEGACY_100MS = "8acaa12b1a01ab829b3bb166e3bb2c2a55d1f2c3ef6dce84038c6f9ac7147ba8"
# Initial variable-budget runner stopped immediately after playing the last ply.
BEFORE_LIMIT_FIX = "b12e65ebd380a1c1fed0c35ce5f7c6e98ba1c7de6c3db9f6721ce2b83f3457eb"


def check(ok, what):
    if not ok:
        raise ValueError(what)


def load(root, shard, openings, shared, ms):
    folder = root / f"shard-{shard}"
    meta = json.loads((folder / "inputs.json").read_text())
    check(meta.pop("shard") == shard, "wrong shard index")
    check(meta.pop("openings") == openings[shard::4], "opening list changed")
    check(meta["playMs"] == ms and meta["maxPlies"] == 200, "wrong time or ply limit")
    check(meta["script"] == hashlib.sha256((HERE / "match.cjs").read_bytes()).hexdigest()
          or meta["script"] == BEFORE_LIMIT_FIX
          or (ms == 100 and meta["script"] == LEGACY_100MS),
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


def merge(root, ms=100):
    check(ms in TIME_CONTROLS, "unsupported time control")
    openings = (HERE / "openings-50.usi").read_text().splitlines()
    check(len(openings) == len(set(openings)) == 50, "expected 50 distinct openings")
    shared = {}
    shards = [load(root, i, openings, shared, ms) for i in range(4)]
    trial = root / "trial.json"
    if trial.exists():
        check(json.loads(trial.read_text()) == {**shared, "openings": openings},
              "trial manifest does not match the four shards")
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
                  ("resign", "win", "mate", "repetition", "perpetual-check", "limit"), "unexpected result")
            if reason in ("limit", "mate"):
                check(len(moves) == len(start) + 200, "wrong final ply")
                last = black if len(moves) % 2 else ("K" if black == "Y" else "Y")
                check(winner == (last if reason == "mate" else "-"), "wrong last-move result")
                if shared["script"] == BEFORE_LIMIT_FIX and reason == "limit":
                    result = subprocess.run(["node", HERE / "match.cjs", "--check-limit"],
                                            input=" ".join(moves), text=True, capture_output=True,
                                            check=True, timeout=15).stdout.strip()
                    check(result in ("mate", "limit"), "invalid adjudication")
                    if result == "mate":
                        print(f"game {len(lines)+1}: final ply mates, winner {last}", file=sys.stderr)
                        winner, reason = last, result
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
    parser.add_argument("--ms", type=int, choices=TIME_CONTROLS, default=100,
                        help="required budget per move for both engines (default 100)")
    args = parser.parse_args()
    print("\n".join(merge(args.root, args.ms)))
