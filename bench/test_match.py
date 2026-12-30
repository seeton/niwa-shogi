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
        # Both stand-ins resign on their first turn. Check the requested
        # interval at the timer boundary without waiting out 100 games.
        self.engine = self.work / "engine"
        self.engine.write_text("""#!/usr/bin/env python3
import sys
for line in sys.stdin:
    command = line.strip()
    if command == "usi":
        print("usiok", flush=True)
    elif command == "isready":
        print("info string nn.bin progress.bin", flush=True)
        print("readyok", flush=True)
    elif command == "stop":
        print("bestmove resign", flush=True)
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
