#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""语音桥：StickS3 录音 -> WAV -> whisper.cpp 转写 -> (可选) opencode

用法:
  python3 tools/voice_bridge.py                 # 监听设备，每次录音自动保存+转写
  python3 tools/voice_bridge.py --run           # 转写后直接 `opencode run "<文本>"`
  python3 tools/voice_bridge.py --once          # 收到一段就退出
  python3 tools/voice_bridge.py --file x.wav    # 只转写已有音频
"""
import argparse
import array
import glob
import os
import shutil
import subprocess
import sys
import time
import wave

try:
    from zhconv import convert as _zh_convert
except Exception:
    _zh_convert = None

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")


def find_port():
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    return ports[0] if ports else None


def transcribe(wav_path, model):
    exe = shutil.which("whisper-cli")
    if not exe:
        print("⚠️  未安装 whisper-cli：brew install whisper-cpp")
        return None
    if not os.path.exists(model):
        print("⚠️  模型不存在：%s" % model)
        print("   下载：curl -L -o %s https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin" % model)
        return None
    r = subprocess.run([exe, "-m", model, "-f", wav_path, "-l", "zh",
                        "--prompt", "以下是普通话的句子。",
                        "-nt", "-np"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        print("⚠️  whisper 失败：%s" % (r.stderr[-300:]))
        return None
    text = " ".join(l.strip() for l in r.stdout.splitlines() if l.strip())
    if text and _zh_convert:
        try:
            text = _zh_convert(text, "zh-cn")
        except Exception:
            pass
    return text or None


def run_opencode(text, cwd=None):
    exe = shutil.which("opencode")
    if not exe:
        print("⚠️  未找到 opencode CLI")
        return
    print("🤖 opencode run %r" % text)
    subprocess.run([exe, "run", text], cwd=cwd)


def listen(args):
    try:
        import serial
    except ImportError:
        print("❌ 需要 pyserial：pip3 install pyserial")
        sys.exit(1)

    port = args.port or find_port()
    if not port:
        print("❌ 找不到设备串口（ls /dev/cu.usbmodem*）")
        sys.exit(1)
    os.makedirs(args.outdir, exist_ok=True)
    ser = serial.Serial(port, 115200, timeout=0.2)
    print("🎙  监听 %s —— 在设备上进入「语音输入」，按住 A 说话" % port)
    print("    （设备屏幕会显示「电脑已连接」）")

    last_hi = 0.0
    last_time = 0.0
    while True:
        now = time.time()
        if now - last_hi > 2.0:            # 心跳握手，让设备显示已连接
            last_hi = now
            try:
                ser.write(b"[host] hi\n")
                ser.flush()
            except Exception:
                pass
        if now - last_time > 30.0:         # 每 30 秒同步菜单时钟
            last_time = now
            try:
                ser.write(("[time] %s\n" % time.strftime("%Y-%m-%d %H:%M:%S")).encode())
                ser.flush()
            except Exception:
                pass
        line = ser.readline().decode("utf-8", "replace").strip()
        if not line:
            continue
        if line.startswith("[voice] selftest"):
            print(line)
            continue
        if not line.startswith("[voice] audio"):
            continue

        try:
            ser.write(b"[ack]\n")          # 告诉设备：已收到，转写中
            ser.flush()
        except Exception:
            pass
        parts = line.split()
        samples = int(parts[2])
        rate = int(parts[3])
        need = samples * 2
        data = bytearray()
        t0 = time.time()
        while len(data) < need and time.time() - t0 < 15:
            more = ser.read(min(4096, need - len(data)))
            if more:
                data += more
        if len(data) < need:
            print("⚠️  音频不完整 %d/%d bytes" % (len(data), need))
            continue

        # 音量归一化：录音偏小时自动放大，提升识别率
        try:
            pcm = array.array("h")
            pcm.frombytes(bytes(data))
            peak = max((abs(v) for v in pcm), default=0)
            if 0 < peak < 12000:
                gain = min(4.0, 20000.0 / peak)
                for i in range(len(pcm)):
                    v = int(pcm[i] * gain)
                    pcm[i] = 32767 if v > 32767 else (-32768 if v < -32768 else v)
                data = pcm.tobytes()
                print("🔊 音量归一化 x%.2f" % gain)
        except Exception:
            pass

        path = os.path.join(args.outdir, time.strftime("voice_%Y%m%d_%H%M%S.wav"))
        with wave.open(path, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(rate)
            w.writeframes(bytes(data))
        print("💾 %s  (%.2fs)" % (path, samples / rate))

        text = transcribe(path, args.model)
        if text:
            print("📝 %s" % text)
            try:
                ser.write(("[text] %s\n" % text).encode("utf-8"))
                ser.flush()
            except Exception:
                pass
            if not args.no_copy:
                try:
                    subprocess.run(["pbcopy"], input=text.encode("utf-8"), check=False)
                    print("📋 已复制到剪贴板，可直接粘贴到 opencode")
                except Exception:
                    pass
            if args.run:
                run_opencode(text, args.dir)
        else:
            print("（未转写 / 空音频）")

        if args.once:
            ser.close()
            return


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", default=None)
    ap.add_argument("--model", default=os.path.expanduser("~/.cache/whisper/ggml-base.bin"))
    ap.add_argument("--outdir", default=os.path.join(ROOT, "voice_clips"))
    ap.add_argument("--once", action="store_true")
    ap.add_argument("--run", action="store_true", help='转写后执行 opencode run "<文本>"')
    ap.add_argument("--dir", default=None, help="opencode run 的工作目录（默认当前目录）")
    ap.add_argument("--no-copy", action="store_true", help="不自动复制到剪贴板")
    ap.add_argument("--file", default=None, help="只转写已有 wav 文件")
    args = ap.parse_args()

    if args.file:
        text = transcribe(args.file, args.model)
        print(text or "(空)")
        if text and args.run:
            run_opencode(text)
        return

    listen(args)


if __name__ == "__main__":
    main()
