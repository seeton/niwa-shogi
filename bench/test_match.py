"""Run with Python 3, Node.js and the match runner's tsshogi dependency."""
import contextlib
import io
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from merge import HERE, merge


class MatchTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)
        self.output = self.work / "trial"
        for weight in ("nn.bin", "progress.bin", "eval_options.txt"):
            (self.work / weight).write_text("fixture")
        # By default both stand-ins resign on their first turn. For a replay
        # each follows the recorded moves while the position matches.
        self.engine = self.work / "engine"
        self.engine.write_text("""#!/usr/bin/env python3
import sys
game = []
reply = "resign"
for line in sys.stdin:
    command = line.strip()
    if command == "usi":
        print("usiok", flush=True)
    elif command == "isready":
        print("info string nn.bin progress.bin", flush=True)
        print("readyok", flush=True)
    elif command.startswith("position startpos moves "):
        played = command.split()[3:]
        reply = game[len(played)] if len(played) < len(game) and game[:len(played)] == played else "resign"
    elif command == "stop":
        print("bestmove " + reply, flush=True)
    elif command == "quit":
        break
""")
        self.engine.chmod(0o700)
        self.timer = self.work / "timer.cjs"
        self.timer.write_text("""
const timers = require('node:timers/promises');
const delay = timers.setTimeout;
timers.setTimeout = ms => {
  require('node:fs').appendFileSync('intervals', ms + '\\n');
  return delay(2);
};
""")

    def run_shard(self, index, ms=None, *, error=None):
        intervals = self.work / "intervals"
        intervals.write_text("")
        cmd = ["node", "--require", self.timer, HERE / "match.cjs", self.engine,
               self.engine, self.work, self.output, str(index)]
        if ms is not None:
            cmd += ["--ms", str(ms)]
        result = subprocess.run(cmd, cwd=self.work, text=True, capture_output=True, timeout=12)
        if error:
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)
            self.assertEqual(intervals.read_text(), "")
        else:
            self.assertEqual(result.returncode, 0, result.stderr)
        return [int(s) for s in intervals.read_text().splitlines()]

    def test_old_results(self):
        with contextlib.redirect_stderr(io.StringIO()):
            lines = merge(HERE / "results/series100")
        self.assertEqual(lines, (HERE / "results/games-100.usi").read_text().splitlines())

    def test_mate_on_last_ply(self):
        # Engine game from opening 17. L*1c checkmates after exactly 200
        # additional plies, without a subsequent turn to send "resign".
        moves = """
        2g2f 8c8d 7g7f 8d8e 8h7g 4a3b 7i8h 3c3d 6i7h 2b7g+ 8h7g 3a2b 9g9f 9c9d 1g1f 1c1d 3i3h
        2b3c 4g4f 7a7b 3g3f 7c7d 2i3g 8a7c 6g6f 6c6d 2f2e 6a5b 3g4e 3c4d 2e2d 2c2d 2h2d P*2c
        2d2g 7b6c 3h4g 5a4b 4i4h 6d6e 6f6e 7c6e P*2b 3b2b 7g8h 8e8f 8g8f P*6f 4g5f 8b8f P*6d
        6c5d 8h8g 8f8e P*8f 8e8b 7f7e 2b3b 7e7d P*7b P*2b 3b2b B*7f 6f6g+ 7h6g B*8h 5f6e 5d6e
        7f6e 8h9i+ S*6c 5b5a N*5f 4d4e 4f4e 9i5e 6e4c+ 4b4c S*4d 4c4b 4d5e L*6e 4e4d 6e6g+ 4d4c+
        4b4c B*7f 4c4b 7f6g B*8h 5e4d 2a3c L*2f P*4g 4h4g P*4f 4g4f N*2e 6g7f P*6e 2f2e 3c2e
        2g2e 8h7i+ N*2f L*3b 4f4g 4b3a N*4c 3a2a 4c5a+ S*3h 4g3g G*4g 3g3h 4g3h 5i5h G*6f 5h4g
        6f7f S*4c 7b7c 8g7f 7i6i 4g4f B*2h 4f4e 6i4g 4d5e 2h1i+ 5a5b L*5d 4e4d 4g3f 4d5c 3f2e
        2f1d 1a1d 7d7c+ 2e2f P*4d 8b9b 7c8c 5d5e 8c9b 5e5f 6c5d+ R*4g 1f1e N*3a 5c6c 2f4d 5d4d
        4g4d+ G*5d 1i1h R*4b S*8c P*2g 1h2g B*6a 3a4c 4b4a+ 2a1b 7f6e 2g5d 6e5d S*7d 6c6b S*7c
        6b7a 8c9b 6a7b+ 3d3e 1e1d 4d1d 7b7c G*8a 7a6b 1d5d B*4b N*1d S*1a S*2a G*5c 5d5c 6b5c
        1b1a R*3a 1a1b 7c7d S*3c 4b5a+ G*1e 7d5f 1b1c P*2d 2c2d 4a4c P*4b 5a4b P*4e S*3d 8a7a
        4b3c 7a6b 5c4d 6b5c 4d5c 3b3c G*2c 2b2c 3d2c+ 1c2c 4c3c 2c1b L*1c
        """.split()
        self.assertEqual(" ".join(moves[:17]), (HERE / "openings-50.usi").read_text().splitlines()[16])
        self.assertEqual(len(moves), 217)
        self.engine.write_text(self.engine.read_text().replace("game = []", f"game = {moves!r}"))
        self.run_shard(0, 1400)
        rows = (self.output / "shard-0/match100.jsonl").read_text().splitlines()
        self.assertEqual(len(rows), 26)
        for row, winner in zip(rows[8:10], "YK"):
            game = json.loads(row)
            self.assertEqual(game["history"], moves)
            self.assertEqual((game["reason"], game["winner"]), ("mate", winner))
            self.assertEqual(list(map(len, game["times"])), [100, 100])
        for n, result in [(217, "mate"), (216, "limit")]:
            reply = subprocess.run(["node", HERE / "match.cjs", "--check-limit"],
                                   input=" ".join(moves[:n]), text=True, capture_output=True,
                                   check=True, timeout=12)
            self.assertEqual(reply.stdout.strip(), result)

    def test_default_and_invalid(self):
        for bad in ("", 0, 14, "0.14", 1401):
            self.run_shard(0, bad, error="Usage:")
        self.assertEqual(self.run_shard(0), [100] * 27)
        self.assertEqual(self.run_shard(0, 100), [100])  # warm-up only

    def test_budgets_and_merge(self):
        for ms in (140, 1400):
            self.output = self.work / str(ms)
            for index, count in enumerate((26, 26, 24, 24)):
                self.assertEqual(self.run_shard(index, ms), [ms] * (count + 1))
            summary = io.StringIO()
            with contextlib.redirect_stderr(summary):
                self.assertEqual(len(merge(self.output, ms)), 100)
            for side in "YK":
                self.assertIn(f"{side} moves=50 ms median=", summary.getvalue())
            with self.assertRaisesRegex(ValueError, "wrong time"):
                merge(self.output)
            path = self.output / "shard-3/inputs.json"
            original = json.loads(path.read_text())
            for key, value in (("playMs", 100), ("script", "unknown"), ("node", "changed")):
                path.write_text(json.dumps({**original, key: value}))
                with self.assertRaises(ValueError):
                    merge(self.output, ms)

    def test_resume_and_reject_mixed_trials(self):
        self.run_shard(1, 140)
        path = self.output / "shard-1/match100.jsonl"
        partial = "".join(path.read_text().splitlines(keepends=True)[:24])
        path.write_text(partial)
        for index in (0, 1):
            self.run_shard(index, 1400, error="Inputs changed")
        self.assertEqual(path.read_text(), partial)
        self.assertEqual(self.run_shard(1, 140), [140] * 3)
        self.assertTrue(path.read_text().startswith(partial))
        self.assertEqual(len(path.read_text().splitlines()), 26)


if __name__ == "__main__":
    unittest.main()
