#!/usr/bin/env python3
"""
@file receiver.py
@brief PC-side receiver/sender for the Waveshare USB-TO-LoRa dongle (mesh version).

Packet = 8 B mesh header (src, dst, seq: u16; ttl, msg_id: u8; little-endian) + payload.
  msg_id 0 MEASUREMENTS: batt mV(2) temp 0.1C(2, signed) hum(2) fire mask(1) smoke(1)
                         sound(1, dB re 1 mV RMS + 40) shots(1) saw(1, seconds)
                         old 8 B payloads (no mic) still decode
  msg_id 1 LOCALIZATION: lat 1e-7 deg(4) lon 1e-7 deg(4) alt m(2) sats(1) hdop 0.1(1)
Duplicates -> the same node heard via several relays r dropped by src, seq.
2 send: type "<node id> <text>", e.g. "2 hello" or "0x0002 hello".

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
HEADER = struct.Struct("<HHHBB")
MEASUREMENT_OLD = struct.Struct("<HhHBB")  # firmware b4 the microphone
MEASUREMENT = struct.Struct("<HhHBBBBB")
LOCALIZATION = struct.Struct("<iihBB")
MSG_MEASUREMENTS = 0
MSG_LOCALIZATION = 1
MSG_TEXT = 0xFF  # PC -> node, nodes just log it
IDLE_GAP_S = 0.03  # no bytes 4 this long -> LoRa packet ended
DEDUP_SIZE = 256


def default_port():
    """@brief Dongle path by USB id, falls back 2 /dev/ttyACM0."""
    found = glob.glob("/dev/serial/by-id/usb-1a86_*")
    return found[0] if found else "/dev/ttyACM0"


def describe_measurement(payload):
    """@brief Format a MEASUREMENTS payload (old 8 B or new 11 B)."""
    if len(payload) >= MEASUREMENT.size:
        batt, temp, hum, fire, smoke, sound, shots, saw = MEASUREMENT.unpack_from(payload)
    else:
        (batt, temp, hum, fire, smoke), sound, shots, saw = MEASUREMENT_OLD.unpack_from(payload), None, 0, 0

    temp_s = "ERR" if temp == -32768 else f"{temp / 10:.1f} C"
    hum_s = "n/a" if hum == 0xFFFF else str(hum)
    smoke_s = "ERR" if smoke == 0xFF else f"{smoke * 20} mV"
    fire_s = f"FIRE 0b{fire:04b}" if fire else "no fire"
    mic_s = ""

    if sound is not None:
        mic_s = " sound=" + ("ERR" if sound == 0xFF else f"{sound - 40} dBmV")
        mic_s += f" !!! GUNSHOT x{shots} !!!" if shots else ""
        mic_s += f" !!! CHAINSAW {saw} s !!!" if saw else ""

    return f"batt={batt} mV temp={temp_s} hum={hum_s} {fire_s} smoke={smoke_s}{mic_s}"


def describe_localization(payload):
    """@brief Format a LOCALIZATION payload w/ a Maps link."""
    lat, lon, alt, sats, hdop = LOCALIZATION.unpack_from(payload)
    lat, lon = lat / 1e7, lon / 1e7
    return (f"POSITION {lat:.7f}, {lon:.7f} alt={alt} m sats={sats} hdop={hdop / 10:.1f} "
            f"https://maps.google.com/?q={lat:.7f},{lon:.7f}")


def describe(msg_id, payload):
    """@brief Decode a payload by msg_id, unknown ones r dumped as hex."""
    if msg_id == MSG_MEASUREMENTS and len(payload) >= MEASUREMENT_OLD.size:
        return describe_measurement(payload)

    if msg_id == MSG_LOCALIZATION and len(payload) >= LOCALIZATION.size:
        return describe_localization(payload)

    return f"msg_id={msg_id} raw={payload.hex(' ')}"


def handle_packet(data, seen):
    """
    @brief Print one packet unless its (src, seq) was already seen.
    @param data raw packet
    @param seen list of recent (src, seq) pairs
    """
    stamp = time.strftime("%H:%M:%S")

    if len(data) < HEADER.size:
        print(f"[{stamp}] short packet, raw: {data!r}", flush=True)
        return

    src, dst, seq, ttl, msg_id = HEADER.unpack_from(data)

    if (src, seq) in seen:
        return

    seen.append((src, seq))
    del seen[:-DEDUP_SIZE]
    print(f"[{stamp}] src=0x{src:04X} dst=0x{dst:04X} seq={seq} ttl={ttl}: "
          f"{describe(msg_id, data[HEADER.size:])}", flush=True)


def reader(port):
    """@brief Thread: split the byte stream into packets by idle gap."""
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
    """@brief Mesh text message 4 a node."""
    return HEADER.pack(PC_NODE_ID, dst, seq, MAX_TTL, MSG_TEXT) + text.encode()


def main():
    name = sys.argv[1] if len(sys.argv) > 1 else default_port()
    port = serial.Serial(name, 115200, timeout=0.01)
    print(f"listening on {name} | send: <node id> <text> | Ctrl+C quits", flush=True)
    threading.Thread(target=reader, args=(port,), daemon=True).start()
    seq = random.randrange(0x10000)  # random start so nodes dont drop us as dups after restart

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
