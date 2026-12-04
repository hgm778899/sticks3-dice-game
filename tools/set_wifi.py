#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""把 WiFi 账号写入 StickS3（存 NVS，掉电保存）

用法:
  python3 tools/set_wifi.py "家里的WiFi" "密码"
  python3 tools/set_wifi.py            # 交互输入

注意: 密码里不要包含 | 字符
"""
import glob
import sys
import time

import serial

ports = sorted(glob.glob("/dev/cu.usbmodem*"))
port = ports[0] if ports else None
if not port:
    print("❌ 找不到设备串口（检查 USB 连接）")
    sys.exit(1)

if len(sys.argv) >= 3:
    ssid, pwd = sys.argv[1], sys.argv[2]
else:
    ssid = input("WiFi 名称 (SSID): ").strip()
    pwd = input("WiFi 密码: ").strip()

if "|" in ssid or "|" in pwd:
    print("❌ SSID/密码里不能有 |")
    sys.exit(1)

ser = serial.Serial(port, 115200, timeout=0.3)
time.sleep(0.4)
ser.reset_input_buffer()
ser.write(("[wifi] %s|%s\n" % (ssid, pwd)).encode())
ser.flush()

end = time.time() + 5
ok = False
while time.time() < end:
    line = ser.readline().decode("utf-8", "replace").strip()
    if line:
        print(line)
    if "wifi saved" in line:
        ok = True
        break
ser.close()

if ok:
    print("✅ 已保存 WiFi: %s" % ssid)
    print("   进「网络收音机」会自动连接")
else:
    print("❌ 没有收到确认，重试一次或检查串口是否被别的程序占用")
    sys.exit(1)
