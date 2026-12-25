#!/usr/bin/env python3
"""Pretends to be a slow line: passes UDP packets between one client and the server.

    tools/slow_line.py <port to listen on> <port of the server> <kbit/s> [buffer in ms] [percent lost by chance]

Only the way to the player is slow. Like a real router it keeps a queue, and throws away what no longer fits.
tools/play_test.py starts it with --line.
"""
import collections
import random
import select
import socket
import sys
import time

DELAY = 0.02  # seconds
SMALLEST_BUFFER = 20000  # bytes


def main():
    listen, target, kbits, *rest = sys.argv[1:]
    rate = float(kbits) * 1000 / 8  # bytes per second
    buffer = max(SMALLEST_BUFFER, rate * float(rest[0] if rest else 200) / 1000)
    lost = float(rest[1] if len(rest) > 1 else 0) / 100
    to_client = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    to_client.bind(("127.0.0.1", int(listen)))
    to_server = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    to_server.connect(("127.0.0.1", int(target)))
    for s in (to_client, to_server):
        s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1 << 22)

    client = None
    queue = collections.deque()  # (time of arrival, packet)
    queued = 0  # bytes
    line_free = time.time()  # when the line has sent everything it took on so far
    while True:
        now = time.time()
        while queue and queue[0][0] <= now:
            _, packet = queue.popleft()
            queued -= len(packet)
            if client:
                to_client.sendto(packet, client)
        wait = min(0.05, max(0, queue[0][0] - now)) if queue else 0.05
        ready, _, _ = select.select([to_client, to_server], [], [], wait)
        try:
            if to_client in ready:
                packet, client = to_client.recvfrom(65536)
                to_server.send(packet)
            if to_server in ready:
                packet = to_server.recv(65536)
                if queued > buffer or random.random() < lost:
                    continue
                line_free = max(line_free, time.time()) + (len(packet) + 28) / rate  # 28 bytes of IP and UDP
                queue.append((line_free + DELAY, packet))
                queued += len(packet)
        except OSError:
            pass  # the server has not started yet, or is gone


if __name__ == "__main__":
    main()
