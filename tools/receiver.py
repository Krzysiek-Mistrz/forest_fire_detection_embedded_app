#!/usr/bin/env python3

"""
PC-side receiver for the Waveshare USB-TO-LoRa dongle (mesh version)
Every packet from the nodes starts with a 7 B mesh header: src(2) dst(2) seq(2) ttl(1), all little-endian, then the payload.
Duplicates (the same node heard via several relays) are dropped by (src, seq).
To send: type "<node id> <text>", e.g. "2 hello" or "0x0002 hello" -> goes to node 2 as a mesh message.
Usage: python3 tools/receiver.py [port]
!!!requires pyserial!!!
"""

import glob
import random
import struct
import sys
import threading
import time
import serial

PC_NODE_ID = 0xFFFF
MAX_TTL = 5
HEADER = struct.Struct("<HHHB")
IDLE_GAP_S = 0.03  # no bytes 4 this long -> one LoRa packet ended
DEDUP_SIZE = 256


def default_port():
    found = glob.glob("/dev/serial/by-id/usb-1a86_*")

    return found[0] if found else "/dev/ttyACM0"


def handle_packet(data, seen):
    stamp = time.strftime("%H:%M:%S")

    if len(data) < HEADER.size:
        print(f"[{stamp}] short packet, raw: {data!r}", flush=True)
        return

    src, dst, seq, ttl = HEADER.unpack_from(data)

    if (src, seq) in seen:
        return

    seen.append((src, seq))
    del seen[:-DEDUP_SIZE]
    text = data[HEADER.size:].rstrip(b"\r\n").decode(errors="replace")
    print(f"[{stamp}] src=0x{src:04X} dst=0x{dst:04X} seq={seq} ttl={ttl}: {text}", flush=True)


def reader(port):
    buf = b""
    seen = []
    last = time.monotonic()

    while True:
        chunk = port.read(port.in_waiting or 1)
        now = time.monotonic()

        if chunk:
            buf += chunk
            last = now
        elif buf and now - last >= IDLE_GAP_S:
            handle_packet(buf, seen)
            buf = b""


def build_message(dst, text, seq):
    return HEADER.pack(PC_NODE_ID, dst, seq, MAX_TTL) + text.encode()


def main():
    name = sys.argv[1] if len(sys.argv) > 1 else default_port()
    port = serial.Serial(name, 115200, timeout=0.01)
    print(f"listening on {name} | send: <node id> <text> | note -> Ctrl+C terminates", flush=True)
    threading.Thread(target=reader, args=(port,), daemon=True).start()
    seq = random.randrange(0x10000)  # random start so nodes dont drop us as duplicates after a restart

    try:
        for line in sys.stdin:
            parts = line.strip().split(maxsplit=1)

            if len(parts) != 2:
                print("usage: <node id> <text>", flush=True)
                continue

            try:
                dst = int(parts[0], 0)
            except ValueError:
                print("node id must be a number, e.g. 2 or 0x0002", flush=True)
                continue

            port.write(build_message(dst, parts[1], seq))
            seq = (seq + 1) & 0xFFFF

        while True:
            time.sleep(1)

    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
