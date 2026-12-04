#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""同步系统时间到设备（菜单时钟）

用法: python3 tools/sync_time.py [port]
"""
import glob
import sys
import time

import serial

ports = sorted(glob.glob("/dev/cu.usbmodem*"))
port = sys.argv[1] if len(sys.argv) > 1 else (ports[0] if ports else None)
if not port:
    print("❌ 找不到设备串口")
    sys.exit(1)

ser = serial.Serial(port, 115200, timeout=0.2)
time.sleep(0.3)
now = time.strftime("%Y-%m-%d %H:%M:%S")
ser.write(("[time] %s\n" % now).encode())
ser.flush()
time.sleep(0.4)
print("✅ 已同步时间 %s -> %s" % (now, port))
ser.close()
