#!/usr/bin/env python3
"""Sets the odometer ECU clock from the PC clock over the USB-TTL adapter.
Usage: python sync_time.py COM3        (Linux/macOS: /dev/ttyUSB0)
Needs: pip install pyserial"""
import sys, time, datetime, serial

port = sys.argv[1] if len(sys.argv) > 1 else sys.exit(__doc__)
with serial.Serial(port, 115200, timeout=1) as s:
    time.sleep(2)                       # opening the port may reset the board
    s.reset_input_buffer()
    now = datetime.datetime.now()       # PC local time
    s.write(f"time {now:%H:%M:%S}\n".encode())
    print(s.readline().decode(errors="replace").strip())
