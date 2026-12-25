#!/usr/bin/env python3
"""Runs a scripted scenario against a real server and reports the metrics.

    tools/play_test.py smoke                     hidden client on the NVIDIA card
    tools/play_test.py bench --gpu integrated    the same on the processor's graphics
    tools/play_test.py smoke --bots 4            with bots walking around
    tools/play_test.py --bots 16 --seconds 30    server load test, no client

Every process started here is stopped again, also when the test fails or is interrupted.
"""
import argparse
import json
import os
import pathlib
import signal
import socket
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def stop(process, name):
    """Asks the process to end, waits, and reports a crash or a hang as a failure."""
    if process.poll() is None:
        process.send_signal(signal.SIGTERM)
    try:
        code = process.wait(timeout=20)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        return f"{name} did not stop when asked"
    return None if code in (0, -signal.SIGTERM) else f"{name} ended with code {code}"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("scenario", nargs="?", help="client scenario; leave out to test only the server")
    parser.add_argument("--build", default="build-release")
    parser.add_argument("--out", help="default: test-output/<scenario>")
    parser.add_argument("--gpu", choices=["nvidia", "integrated"], default="nvidia")
    parser.add_argument("--bots", type=int, default=0)
    parser.add_argument("--seconds", type=float, default=30, help="length of a run without a client")
    parser.add_argument("--timeout", type=float, default=240)
    parser.add_argument("--world", default="", help="folder of the saved world; empty saves nothing")
    parser.add_argument("--line", help="play over a slow line: kbit/s, or kbit/s,buffer in ms,percent lost. See slow_line.py")
    parser.add_argument("--client-args", default="", help="extra options for the client")
    parser.add_argument("--server-args", default="", help="extra options for the server")
    args = parser.parse_args()

    build = ROOT / args.build
    out = pathlib.Path(args.out) if args.out else ROOT / "test-output" / (args.scenario or "server")
    out = out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    for old in list(out.glob("*.png")) + list(out.glob("*.json")):
        old.unlink()

    environment = dict(os.environ)
    if args.gpu == "nvidia":
        environment.update(__NV_PRIME_RENDER_OFFLOAD="1", __GLX_VENDOR_LIBRARY_NAME="nvidia")

    port = free_port()
    problems = []
    running = []
    with open(out / "server.log", "w") as server_log, open(out / "client.log", "w") as client_log, \
            open(out / "bots.log", "w") as bot_log:
        try:
            server = subprocess.Popen(
                [build / "server_app", "--port", str(port), "--world", args.world, *args.server_args.split(),
                 # Defaults for a quiet, bright world. The first of two equal options counts.
                 "--mode", "creative", "--creatures", "0", "--time", "18000", "--weather", "0", "--metrics", out / "server.json"],
                cwd=build, stdin=subprocess.DEVNULL, stdout=server_log, stderr=subprocess.STDOUT)
            running.append((server, "server"))
            time.sleep(0.5)
            if args.bots:
                bots = subprocess.Popen([build / "bot_app", "--port", str(port), "--count", str(args.bots)],
                                        cwd=build, stdout=bot_log, stderr=subprocess.STDOUT)
                running.append((bots, "bots"))
            client_port = port
            if args.line:
                client_port = free_port()
                line = subprocess.Popen([sys.executable, ROOT / "tools/slow_line.py", str(client_port), str(port), *args.line.split(",")])
                running.append((line, "line"))
                time.sleep(0.3)
            if args.scenario:
                client = subprocess.Popen(
                    [build / "client_app", "--port", str(client_port), "--test", args.scenario, "--out", out, *args.client_args.split()],
                    cwd=build, env=environment, stdout=client_log, stderr=subprocess.STDOUT)
                running.append((client, "client"))
                try:
                    if client.wait(timeout=args.timeout) != 0:
                        problems.append(f"client failed with code {client.returncode}")
                except subprocess.TimeoutExpired:
                    problems.append("client timed out")
            else:
                time.sleep(args.seconds)
            for process, name in running:
                if name != "client" and process.poll() is not None:
                    problems.append(f"{name} stopped too early with code {process.returncode}")
        finally:
            for process, name in reversed(running):
                problem = stop(process, name)
                if problem and problem not in problems:
                    problems.append(problem)

    for name in ("metrics.json", "server.json", "bots.json"):
        if (out / name).exists():
            print(name, json.dumps(json.loads((out / name).read_text()), indent=1))
    if problems:
        print("FAILED:", "; ".join(problems))
        for log in ("client.log", "server.log", "bots.log"):
            print(f"--- {log}\n" + "\n".join((out / log).read_text().splitlines()[-15:]))
        return 1
    print("PASSED, output in", out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
