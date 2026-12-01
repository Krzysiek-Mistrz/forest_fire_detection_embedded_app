#!/usr/bin/env python3

"""
PC-side receiver for the Waveshare USB-TO-LoRa dongle
Displays data received via LoRa; any text entered followed by the Enter key is transmitted over the air.
Usage: python3 tools/receiver.py [port]
!!!requires pyserial!!!
"""

import glob
import sys
import threading
import time
import serial


def default_port():
    found = glob.glob("/dev/serial/by-id/usb-1a86_*")
    
    return found[0] if found else "/dev/ttyACM0"


def reader(port):
    buf = b""
    
    while True:
        buf += port.read(port.in_waiting or 1)
        
        while b"\n" in buf:
            line, buf = buf.split(b"\n", 1)
            text = line.rstrip(b"\r").decode(errors="replace")
            print(f"[{time.strftime('%H:%M:%S')}] {text}", flush=True)


def main():
    name = sys.argv[1] if len(sys.argv) > 1 else default_port()
    port = serial.Serial(name, 115200, timeout=0.2)
    print(f"listening on {name} | note -> Ctrl+C terminates", flush=True)
    threading.Thread(target=reader, args=(port,), daemon=True).start()
    
    try:
        for line in sys.stdin:
            port.write((line.rstrip("\n") + "\r\n").encode())
        while True:
            time.sleep(1)
            
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
