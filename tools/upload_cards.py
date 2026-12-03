#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""上传题库到 StickS3 (SPIFFS /cards.txt)

用法:
  python3 tools/upload_cards.py [cards.txt] [port]

文件格式:
  每行一张卡:  T:真心话内容   或   D:大冒险内容
  空行和 # 开头的行忽略
  单卡建议 ≤24 个汉字（屏幕 2 行内显示）
"""
import serial, sys, time, os

HERE = os.path.dirname(os.path.abspath(__file__))
path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, "..", "cards.txt")
PORT = sys.argv[2] if len(sys.argv) > 2 else None
if not PORT:
    import glob
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    PORT = ports[0] if ports else "/dev/cu.usbmodem101"

lines = []
for raw in open(path, encoding="utf-8"):
    s = raw.strip()
    if s and not s.startswith("#"):
        lines.append(s)
cards = [l for l in lines if l.startswith("T:") or l.startswith("D:")]
nT = sum(1 for l in cards if l.startswith("T:"))
nD = sum(1 for l in cards if l.startswith("D:"))
print("题库: %s  (T=%d, D=%d)" % (os.path.basename(path), nT, nD))

ser = serial.Serial(PORT, 115200, timeout=0.2)
time.sleep(0.4)

def read_until(pattern, timeout=10.0):
    end = time.time() + timeout
    buf = b""
    while time.time() < end:
        c = ser.read(1)
        if c:
            buf += c
            if pattern in buf and buf.endswith(b"\n"):
                return buf.decode("utf-8", "replace")
    return None

# 发送 'C' 进入导入模式（最多重试 3 次）
ready = False
for _ in range(3):
    ser.write(b"C")
    r = read_until(b"cards ready", 6)
    if r is not None:
        ready = True
        break
if not ready:
    print("❌ 设备未响应 cards ready（波特率/端口/固件？）")
    sys.exit(1)

ser.write(("\n".join(cards) + "\nEND\n").encode("utf-8"))
r = read_until(b"cards saved", 30)
if r is None:
    print("❌ 等待 cards saved 超时")
    sys.exit(1)

line = [l for l in r.splitlines() if "cards saved" in l][-1]
print(line)
ser.close()

if ("T=%d D=%d" % (nT, nD)) in line:
    print("✅ 题库导入成功")
else:
    print("⚠️ 设备计数与文件不一致，请检查")
    sys.exit(1)
