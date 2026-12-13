"""Alternate two niwa_timed binaries, checkpointing after each search."""
import argparse
import hashlib
import json
import subprocess
from pathlib import Path

from report import HERE, summarize


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def save(path, data):
    temp = path.with_suffix(".tmp")
    temp.write_text(data, encoding="utf-8")
    temp.replace(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "candidate", "weights", "output"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--ms", type=int, default=1400, choices=range(1, 5001), metavar="1..5000")
    args = parser.parse_args()
    inputs = HERE / "48.usi"
    positions = inputs.read_text().splitlines()
    references = (HERE / "reference.txt").read_text().splitlines()
    if len(positions) != 48 or len(references) != 48:
        parser.error("expected 48 positions and 48 reference moves")
    programs = [args.baseline.resolve(), args.candidate.resolve()]
    weights = [args.weights / f for f in ("nn.bin", "progress.bin")]
    settings = {"ms": args.ms, "sha256": [sha(f) for f in [inputs] + programs + weights]}
    dest = args.output
    dest.mkdir(parents=True, exist_ok=True)
    manifest = dest / "inputs.json"
    if manifest.exists():
        if json.loads(manifest.read_text()) != settings:
            parser.error("inputs have changed, use a new output directory")
    elif any(dest.iterdir()):
        parser.error("use an empty output directory for a new run")
    else:
        save(manifest, json.dumps(settings) + "\n")

    files = [dest / "baseline.txt", dest / "candidate.txt"]
    results = [f.read_text().splitlines() if f.exists() else [] for f in files]
    for i, position in enumerate(positions):
        for side in (i % 2, 1 - i % 2):
            if len(results[side]) > i:
                continue
            command = [str(programs[side]), str(args.weights.resolve()), str(args.ms)]
            row = subprocess.run(command, check=True, input=position + "\n", text=True,
                                 stdout=subprocess.PIPE, timeout=20).stdout.splitlines()
            if len(row) != 1 or len(row[0].split()) < 12:
                raise RuntimeError(f"invalid response at position {i + 1}")
            results[side].append(row[0])
            save(files[side], "\n".join(results[side]) + "\n")
    for path in files:
        summarize(path, references)


if __name__ == "__main__":
    main()
