"""Measure peak RSS of file-search replay on Linux using GNU time."""
import argparse
from pathlib import Path
from statistics import median
import subprocess
import tempfile


def measure(root, app, tape, source, runs):
    stats = root / "time.txt"
    rss = []
    times = []
    for _ in range(runs):
        result = subprocess.check_output([
            "/usr/bin/time", "-o", stats, "-f", "%M %e", app, "--search-replay", tape, source
        ], timeout=60)
        if result != "2\t蓝色二\n".encode():
            raise RuntimeError(f"wrong selection from {app}")
        memory, seconds = stats.read_text().split()
        rss.append(int(memory))
        times.append(float(seconds))
    return median(rss), median(times)


def bench(root, apps, runs):
    source = root / "rows.txt"
    print("case client tape_bytes peak_KiB seconds")
    for case in ("small", "whitespace", "views"):
        tape = root / f"{case}.tape"
        # The third label stays visible, but selecting row 2 keeps stdout small.
        suffix = b"&" * 2_400_000 if case == "views" else b""
        source.write_bytes("蓝色一\n蓝色二\n蓝色三".encode() + suffix)
        out = subprocess.check_output([
            apps[0], "--search-pick", source, "蓝", "2", "--record", tape
        ], timeout=60)
        if out != "2\t蓝色二\n".encode():
            raise RuntimeError("writer selected the wrong row")
        if case == "whitespace":
            # Isolate whole-input copies from the cost of checking large views.
            with tape.open("ab") as f:
                for _ in range(56):
                    f.write(b" " * (1024 * 1024))
        size = tape.stat().st_size
        if case == "views" and not 54 * 1024 * 1024 < size <= 64 * 1024 * 1024:
            raise RuntimeError(f"unexpected size of four recorded views: {size}")
        for app in apps:
            rss, seconds = measure(root, app, tape, source, runs)
            print(case, app.name, size, rss, seconds, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apps", nargs="+", type=Path, help="paths to Flow examples")
    parser.add_argument("--runs", type=int, default=3)
    args = parser.parse_args()
    if args.runs < 1:
        parser.error("--runs must be positive")
    with tempfile.TemporaryDirectory() as tmp:
        bench(Path(tmp), [app.resolve() for app in args.apps], args.runs)
