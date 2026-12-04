#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""上传电台列表到 StickS3（写入 SPIFFS /stations.txt）

用法:
  python3 tools/upload_stations.py             # 用项目根目录的 stations.txt
  python3 tools/upload_stations.py my.txt      # 指定文件

格式（每行一个，| 分隔，支持 http/https）:
  名称|http://example.com/stream.mp3
  # 以 # 开头是注释
"""
import glob
import os
import sys
import time

import serial

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")

path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "stations.txt")
if not os.path.exists(path):
    print("❌ 找不到 %s" % path)
    sys.exit(1)

lines = []
for raw in open(path, encoding="utf-8"):
    line = raw.strip()
    if not line or line.startswith("#"):
        continue
    if "|" not in line:
        print("⚠️  跳过格式不对的行: %s" % line)
        continue
    lines.append(line)

if not lines:
    print("❌ 没有有效电台")
    sys.exit(1)

ports = sorted(glob.glob("/dev/cu.usbmodem*"))
port = ports[0] if ports else None
if not port:
    print("❌ 找不到设备串口")
    sys.exit(1)

ser = serial.Serial(port, 115200, timeout=0.3)
time.sleep(0.4)
ser.reset_input_buffer()
ser.write(b"[stations]\n")
ser.flush()

end = time.time() + 4
while time.time() < end:
    line = ser.readline().decode("utf-8", "replace").strip()
    if "stations begin" in line:
        break
else:
    print("❌ 设备没有进入接收状态")
    ser.close()
    sys.exit(1)

for item in lines:
    ser.write((item + "\n").encode())
    time.sleep(0.02)
ser.write(b"[end]\n")
ser.flush()

end = time.time() + 6
for _ in range(40):
    line = ser.readline().decode("utf-8", "replace").strip()
    if line:
        print(line)
    if "stations " in line and "begin" not in line:
        break
ser.close()
print("✅ 已上传 %d 个电台（进「网络收音机」生效）" % len(lines))
