"""Run a fresh CLI process for every operation to verify the public, durable path."""
import csv
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    exe = Path(sys.argv[1]).resolve()
    fixtures = Path(sys.argv[2]).resolve()
    key = fixtures / "daily-key.json"

    def run(*args, success=True):
        result = subprocess.run([str(exe), *map(str, args)], capture_output=True)
        if (result.returncode == 0) != success:
            raise AssertionError((args, result.returncode, result.stderr.decode(errors="replace")))
        return result.stdout.decode("utf-8")

    with tempfile.TemporaryDirectory() as work:
        folder = Path(work)
        db = folder / "market.sqlite"
        run("instrument", db, fixtures / "instrument.json")
        run("calendar", db, fixtures / "calendar.json")
        run("factors", db, fixtures / "factors.json")
        run("replay", db, fixtures / "replay.jsonl")
        initial = run("inspect", db, key)
        run("replay", db, fixtures / "replay.jsonl")
        assert run("inspect", db, key) == initial
        exact = folder / "actual.jsonl"
        run("export", db, key, 0, 2000000000000000, exact, "SMA:2")
        meta, *rows = [json.loads(line) for line in exact.read_text().splitlines()]
        assert [row["bar"]["close"] for row in rows] == ["9", "10", "12", "12"]
        assert [row["indicators"][0] for row in rows] == [None, 9.5, 11.0, 12.0]
        assert meta["instrument"]["currency"] == "POINT" and meta["formula_version"] == 1
        assert meta["coverage"] and meta["provenance"] and meta["version"] == json.loads(initial.splitlines()[0])["version"]
        view = folder / "one.csv"
        run("export", db, key, rows[2]["bar"]["time"], rows[3]["bar"]["time"], view, "SMA:2")
        with view.open(newline="") as stream:
            only, = csv.DictReader(stream)
        assert only["close"] == "12" and float(list(only.values())[-1]) == 11
        run("derive", db, key, 0, 2000000000000000, exact, "forward", "day", "demo-factors", "latest", 4, "SMA:2")
        adjusted = [json.loads(line) for line in exact.read_text().splitlines()]
        assert [float(row["bar"]["close"]) for row in adjusted[1:]] == [4.5, 5.0, 12.0, 12.0]
        assert adjusted[0]["provenance"]
        run("record", db, db, success=False)
        assert run("inspect", db, key) == initial
        log = folder / "recording.jsonl"
        run("record", db, log)
        restored = folder / "restored.sqlite"
        run("replay", restored, log)
        clone = run("inspect", restored, key).splitlines()[1:]
        assert clone == initial.splitlines()[1:]


if __name__ == "__main__":
    main()
