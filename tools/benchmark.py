#!/usr/bin/env python3
"""Measures the game on both GPUs plus a server with 16 bots, and adds rows to the benchmark table.

    tools/benchmark.py "2.3 smaller geometry"     measure and add rows to docs/journal/benchmarks.md
    tools/benchmark.py --dry-run test             measure and only print

The parts run one after another on purpose: anything running next to a benchmark changes its numbers.
Takes about a minute.
"""
import argparse
import datetime
import json
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
TABLE = ROOT / "docs/journal/benchmarks.md"
HEADER = """# Benchmarks

Written by `tools/benchmark.py`. Same seed, same camera positions, 1280x720, no frame cap, nothing else running.
Times are in milliseconds, lower is better.

- **horizon, turning, above, ground**: average frame time looking along the ground, while turning around, from
  high up, and straight down. **1% low** is the slowest frame out of every hundred, over the horizon view.
- **load**: seconds from the first frame until the whole view is on the GPU.
- **RAM / GPU**: MiB used by the client at the end, and MiB of buffers it reserved on the GPU.
- **server tick**: median / p99 with one player (client rows) or 16 bots (server rows).

| Step | Runs on | horizon | 1% low | turning | above | ground | load s | RAM | GPU | server tick | server peak RAM | bytes per column |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
"""


def run(arguments, out):
    result = subprocess.run([ROOT / "tools/play_test.py", *arguments, "--out", out], capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit(result.stdout + result.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("step")
    parser.add_argument("--dry-run", action="store_true")
    parser.add_argument("--skip-integrated", action="store_true", help="the plan asks for it once per phase")
    args = parser.parse_args()

    if os.getloadavg()[0] > 3:
        print(f"Warning: the computer is busy (load {os.getloadavg()[0]:.1f}), numbers may be too high")

    rows = []
    for gpu, label in (("nvidia", "RTX 5060"), ("integrated", "integrated GPU")):
        if gpu == "integrated" and args.skip_integrated:
            continue
        out = ROOT / "test-output" / f"bench-{gpu}"
        run(["bench", "--gpu", gpu], out)
        c = json.loads((out / "metrics.json").read_text())
        s = json.loads((out / "server.json").read_text())
        rows.append(f"| {args.step} | {label} | {c['horizon_frame_ms_avg']:.2f} | {c['horizon_frame_ms_p99']:.2f} "
                    f"| {c['turning_frame_ms_avg']:.2f} | {c['above_frame_ms_avg']:.2f} | {c['ground_frame_ms_avg']:.2f} "
                    f"| {c['load_seconds']:.1f} | {c['rss_mib']:.0f} | {c['gpu_buffers_mib']:.0f} "
                    f"| {s['tick_ms_median']:.2f} / {s['tick_ms_p99']:.2f} | {s['rss_peak_mib']:.0f} | {s['bytes_per_column']:.0f} |")
    out = ROOT / "test-output/bench-server"
    run(["--bots", "16", "--seconds", "15"], out)
    s = json.loads((out / "server.json").read_text())
    rows.append(f"| {args.step} | server, 16 bots | | | | | | | | | {s['tick_ms_median']:.2f} / {s['tick_ms_p99']:.2f} "
                f"| {s['rss_peak_mib']:.0f} | {s['bytes_per_column']:.0f} |")

    print("\n".join(rows))
    if not args.dry_run:
        text = TABLE.read_text() if TABLE.exists() else HEADER
        TABLE.write_text(text.rstrip("\n") + "\n" + "\n".join(rows) + "\n")
        print(f"added to {TABLE.relative_to(ROOT)}, {datetime.datetime.now():%H:%M}")


if __name__ == "__main__":
    main()
