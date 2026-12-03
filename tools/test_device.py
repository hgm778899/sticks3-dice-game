#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""设备回归测试 v4.0 (烧录后跑): python3 tools/test_device.py [port]

覆盖:
  1. 开机 & 板卡识别 & 题库加载
  2. 清零 / 人数设置
  3. 摇骰规则 ×4（判决/轮转/记账/历史记录）
  4. 比大小
  5. 跳过当前玩家 (A+B 的串口等价命令)
  6. 音量 / 音效开关
  7. 题库串口导入（自定义 → 抽卡验证 → 恢复默认）
  8. 记分板翻页（含图表页）
  9. 掉电持久化（players/cur/sips/hist/vol/snd）
 10. 设置页 / 自检页 / 心跳
"""
import serial, time, re, sys, os, glob

PORT = sys.argv[1] if len(sys.argv) > 1 else None
if not PORT:
    import glob
    ports = sorted(glob.glob("/dev/cu.usbmodem*"))
    PORT = ports[0] if ports else "/dev/cu.usbmodem101"
BAUD = 115200
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
INO = os.path.join(ROOT, "StickS3_DiceGame.ino")
CARDS_TXT = os.path.join(ROOT, "cards.txt")

passes, fails = 0, 0

def check(cond, msg):
    global passes, fails
    if cond:
        passes += 1
        print("✅ " + msg)
    else:
        fails += 1
        print("❌ " + msg)

class Dev:
    def __init__(self):
        self.ser = serial.Serial(PORT, BAUD, timeout=0.1)
        self.log = []

    def close(self):
        self.ser.close()

    def reset(self):
        self.ser.setDTR(False)
        self.ser.setRTS(True)
        time.sleep(0.15)
        self.ser.setRTS(False)

    def reopen(self, timeout=15.0):
        try:
            self.ser.close()
        except Exception:
            pass
        end = time.time() + timeout
        while time.time() < end:
            ports = sorted(glob.glob("/dev/cu.usbmodem*"))
            if ports:
                try:
                    self.ser = serial.Serial(ports[0], BAUD, timeout=0.1)
                    time.sleep(0.4)
                    return True
                except Exception:
                    pass
            time.sleep(0.25)
        return False

    def send(self, s):
        self.ser.write(s.encode() if isinstance(s, str) else s)

    def _line(self):
        buf = b""
        t = time.time()
        while time.time() - t < 0.12:
            c = self.ser.read(1)
            if c:
                buf += c
                if c == b"\n":
                    break
        return buf.decode("utf-8", "replace").strip()

    def expect(self, pattern, timeout=10.0, note=""):
        rx = re.compile(pattern)
        end = time.time() + timeout
        while time.time() < end:
            line = self._line()
            if not line:
                continue
            self.log.append(line)
            m = rx.search(line)
            if m:
                return m
        raise AssertionError("timeout: /%s/ %s last=%s" % (pattern, note, self.log[-6:]))

    def state(self):
        self.send("p")
        m = self.expect(r"state mode=(\d+) players=(\d+) cur=(\d+) vol=(\d+) snd=([01]) "
                        r"vc=([01]) page=(\d+) hist=(\d+) app=(\d+) menu=(\d+) tool=(\d+) "
                        r"bpm=(\d+) sw=(\d+) sk=(\d+) mbti=([-A-Z]+) sips=\[([\d,]*)\]")
        sips = [int(x) for x in m.group(16).split(",") if x != ""]
        return {"mode": int(m.group(1)), "players": int(m.group(2)),
                "cur": int(m.group(3)), "vol": int(m.group(4)),
                "snd": int(m.group(5)), "vc": int(m.group(6)),
                "page": int(m.group(7)), "hist": int(m.group(8)),
                "app": int(m.group(9)), "menu": int(m.group(10)),
                "tool": int(m.group(11)), "bpm": int(m.group(12)),
                "sw": int(m.group(13)), "mbti": m.group(15),
                "sk": int(m.group(14)), "sips": sips}

    def roll(self):
        self.send("r")
        end = time.time() + 9
        while time.time() < end:
            line = self._line()
            if not line:
                continue
            self.log.append(line)
            m = re.search(r"mode=(\d+) p(\d+) roll=(\d+),(\d+) -> (.+)$", line)
            if m:
                return {"card": False, "mode": int(m.group(1)), "player": int(m.group(2)),
                        "a": int(m.group(3)), "b": int(m.group(4)), "verdict": m.group(5).strip()}
            m = re.search(r"card p(\d+) (TRUTH|DARE): (.+)$", line)
            if m:
                return {"card": True, "player": int(m.group(1)),
                        "cat": m.group(2), "text": m.group(3).strip()}
        raise AssertionError("roll timeout; last=%s" % self.log[-6:])

def set_mode(dev, target):
    for _ in range(6):
        st = dev.state()
        if st["mode"] == target:
            return st
        dev.send("b")
        dev.expect(r"mode -> \d")
    raise AssertionError("cannot switch to mode %d" % target)

def expected_roll(a, b):
    if a == b == 1:
        return "幸运！免喝一轮", 0, False
    if a == b == 6:
        return "豹王！全场干杯", "ALL", True
    if a == b:
        return "对子！喝%d口啤酒" % a, a, True
    s = a + b
    if s <= 5:
        return "喝1口红酒", 1, True
    if s <= 9:
        return "喝2口啤酒", 2, True
    return "喝1口白酒", 1, True

def main():
    dev = Dev()

    # 1. 开机（先软重启，保证每次回归从干净状态开始）
    dev.send("Z")
    time.sleep(0.6)
    dev.reopen()
    time.sleep(2.2)

    booted = False
    m2 = None
    for attempt in range(3):
        dev.send("I")
        try:
            dev.expect(r"boot ok v4\.0 board=26 players=(\d+) cur=(\d+) vol=(\d+) snd=([01])", 8)
            m2 = dev.expect(r"spiffs=(\d) cards=(\d+)/(\d+)", 20)
            booted = True
            break
        except AssertionError:
            print("  (boot retry %d)" % (attempt + 1))
            time.sleep(0.6)
    check(booted and m2 and m2.group(1) == "1" and (int(m2.group(2)) + int(m2.group(3))) > 0,
          "boot v4.0, board=26, spiffs ok, cards=%s/%s"
          % (m2.group(2) if m2 else "?", m2.group(3) if m2 else "?"))
    time.sleep(2.6)

    # 2. 清零 + 4人
    dev.send("c"); dev.expect(r"stats cleared")
    dev.send("4"); dev.expect(r"players=4")
    st = dev.state()
    check(st["app"] == 0 and st["mode"] == 0 and st["players"] == 4 and st["cur"] == 0
          and st["hist"] == 0 and all(v == 0 for v in st["sips"]),
          "初始状态: 开机主菜单/4人/清零")

    # 时间同步（菜单时钟）
    dev.send("[time] 12:34\n")
    dev.expect(r"\[dice\] time=12:34")
    check(True, "时间同步 [time] 12:34")

    # 2b. 主菜单 + 工具包（秒表/水平仪/节拍器，菜单第 4 项）
    dev.send("m")
    st = dev.state()
    check(st["app"] == 0, "进入主菜单 app=0")
    presses = (4 - st["menu"]) % 5
    for _ in range(presses):
        dev.send("n")
    st = dev.state()
    check(st["menu"] == 4, "菜单选择: 工具包")
    dev.send("e")
    st = dev.state()
    check(st["app"] == 5 and st["tool"] == 0, "进入工具包 (秒表)")
    dev.send("w")
    time.sleep(1.3)
    st = dev.state()
    check(st["sw"] >= 1000, "秒表计时 %dms" % st["sw"])
    sw_val = st["sw"]
    dev.send("w")
    st = dev.state()
    check(st["sw"] >= 1000, "秒表暂停保持 %dms" % st["sw"])
    dev.send("W")
    st = dev.state()
    check(st["sw"] == 0, "秒表清零")
    dev.send("t")
    dev.send("t")
    st = dev.state()
    check(st["tool"] == 2, "切到节拍器")
    b0 = st["bpm"]
    dev.send("u")
    m = dev.expect(r"bpm=(\d+)")
    b1 = int(m.group(1))
    check(b1 == (40 if b0 >= 240 else b0 + 5), "节拍器 BPM %d -> %d" % (b0, b1))
    dev.send("d")
    st = dev.state()
    check(st["app"] == 1, "返回骰子应用")

    # 2c. 口袋先知 MBTI（主菜单第2项）
    dev.send("m")
    st = dev.state()
    for _ in range((1 - st["menu"]) % 5):
        dev.send("n")
    st = dev.state()
    check(st["menu"] == 1, "菜单选择: 口袋先知")
    dev.send("e")
    st = dev.state()
    check(st["app"] == 2, "进入口袋先知")
    dev.send("Y")
    dev.expect(r"mbti start")
    for _ in range(16):
        dev.send("y")
    m = dev.expect(r"mbti result=([A-Z]{4})", 8)
    check(m.group(1) == "ESTJ", "MBTI 全选A -> %s" % m.group(1))
    st = dev.state()
    check(st["mbti"] == "ESTJ", "MBTI 结果已保存")
    dev.send("Y")
    dev.expect(r"mbti start")
    for i in range(16):
        dev.send("y" if (i % 3) else "x")
    m = dev.expect(r"mbti result=([A-Z]{4})", 8)
    check(len(m.group(1)) == 4, "MBTI 混合作答 -> %s" % m.group(1))
    dev.send("m")
    st = dev.state()
    check(st["app"] == 0, "口袋先知返回菜单")

    # 2d. NFC 读写（主菜单第3项，无模块时应安全降级）
    dev.send("m")
    st = dev.state()
    for _ in range((2 - st["menu"]) % 5):
        dev.send("n")
    st = dev.state()
    check(st["menu"] == 2, "菜单选择: NFC 读写")
    dev.send("e")
    m = dev.expect(r"nfc probe=([01])", 8)
    check(m.group(1) in ("0", "1"), "NFC 探测完成 (模块=%s)" % m.group(1))
    st = dev.state()
    check(st["app"] == 3, "进入 NFC 应用")
    dev.send("m")
    st = dev.state()
    check(st["app"] == 0, "NFC 返回菜单")

    # 2e. 语音输入棒（主菜单第4项）
    dev.send("m")
    st = dev.state()
    for _ in range((3 - st["menu"]) % 5):
        dev.send("n")
    st = dev.state()
    check(st["menu"] == 3, "菜单选择: 语音输入棒")
    dev.send("e")
    m = dev.expect(r"mic usb=([01]) hid=([01])", 8)
    check(m.group(1) in ("0", "1"), "USB 麦克风状态=%s" % m.group(1))
    st = dev.state()
    check(st["app"] == 4, "进入语音输入棒")
    dev.send("V")
    m = dev.expect(r"selftest samples=(\d+)", 10)
    check(int(m.group(1)) == 8000, "麦克风自测 samples=%s" % m.group(1))
    dev.send("[text] 测试识别结果\n")
    dev.expect(r"\[voice\] text ok")
    st = dev.state()
    check(st["app"] == 4, "识别结果回显正常")
    dev.send("h")
    dev.expect(r"\[dice\] hid (paste|off)")
    check(True, "HID 键盘触发")
    dev.send("m")
    st = dev.state()
    check(st["app"] == 0, "语音棒返回菜单")

    # 2f. 设置页
    dev.send("s")
    dev.expect(r"settings=1 sk=0")
    st = dev.state()
    check(st["sk"] == 0, "菜单设置=骰子设置")
    dev.send("s")
    dev.expect(r"settings=0")
    dev.send("d")
    st = dev.state()
    check(st["app"] == 1, "回到骰子应用")

    # 3. 摇骰 ×4
    n = 4
    cur = 0
    sips = [0] * 8
    has = False
    hist = 0
    for i in range(4):
        exp_p = (cur + 1) % n if has else cur
        r = dev.roll()
        v, delta, recorded = expected_roll(r["a"], r["b"])
        if delta == "ALL":
            sips = [x + 1 for x in sips]
        else:
            sips[exp_p] += delta
        if recorded:
            hist += 1
        st = dev.state()
        good = (r["mode"] == 0 and r["player"] == exp_p + 1 and r["verdict"] == v
                and st["cur"] == exp_p and st["sips"][:n] == sips[:n]
                and st["hist"] == hist)
        check(good, "掷骰#%d: %d,%d -> %s | 玩家%d | %s | hist=%d"
              % (i + 1, r["a"], r["b"], v, exp_p + 1, st["sips"][:n], st["hist"]))
        cur = exp_p
        has = True

    # 4. 比大小 ×3（轮转/胜负/平局/记账/历史）
    set_mode(dev, 1)
    st = dev.state()
    cur = st["cur"]
    sips = st["sips"] + [0] * (8 - len(st["sips"]))
    hist = st["hist"]
    for i in range(3):
        me = cur if i == 0 else (cur + 1) % n
        them = (me + 1) % n
        r = dev.roll()
        if r["a"] > r["b"]:
            v = "玩家%d 赢！玩家%d 喝1口" % (me + 1, them + 1)
            sips[them] += 1
        elif r["b"] > r["a"]:
            v = "玩家%d 赢！玩家%d 喝1口" % (them + 1, me + 1)
            sips[me] += 1
        else:
            v = "平局！各喝1口"
            sips[me] += 1
            sips[them] += 1
        hist += 1
        st = dev.state()
        check(r["mode"] == 1 and r["player"] == me + 1 and r["verdict"] == v
              and st["sips"][:n] == sips[:n] and st["hist"] == hist and st["cur"] == me,
              "比大小#%d: 玩家%d vs 玩家%d  %d:%d -> %s"
              % (i + 1, me + 1, them + 1, r["a"], r["b"], v))
        cur = me

    # 4b. 2 人局边界: 双方名字不重叠、出手正确
    dev.send("2"); dev.expect(r"players=2")
    st = dev.state()
    me2 = (st["cur"] + 1) % 2   # 上一轮已有结果, 本次掷骰会先轮换
    r = dev.roll()
    names = re.findall(r"玩家(\d)", r["verdict"])
    check(r["mode"] == 1 and r["player"] == me2 + 1
          and len(set(names)) == len(names) and all(x in ("1", "2") for x in names),
          "2人局比大小: 玩家%d 出手, 判决「%s」" % (me2 + 1, r["verdict"]))
    dev.send("4"); dev.expect(r"players=4")
    st = dev.state()
    sips = st["sips"] + [0] * (8 - len(st["sips"]))
    hist = st["hist"]

    # 5. 跳过当前玩家
    st = dev.state()
    old_cur, old_sips, old_hist = st["cur"], st["sips"][:], st["hist"]
    m = dev.expect(r"skip -> p(\d+)") if dev.send("k") is None else None
    st = dev.state()
    check(st["cur"] == (old_cur + 1) % n and st["sips"] == old_sips and st["hist"] == old_hist,
          "跳过: 玩家%d -> 玩家%d, 账目/历史不变" % (old_cur + 1, st["cur"] + 1))

    # 6. 音量 / 音效
    st = dev.state()
    v0 = st["vol"]
    dev.send("+")
    m = dev.expect(r"vol=(\d+)")
    v1 = int(m.group(1))
    check(v1 == min(100, v0 + 20), "音量 +: %d -> %d" % (v0, v1))
    dev.send("-")
    m = dev.expect(r"vol=(\d+)")
    v2 = int(m.group(1))
    check(v2 == max(0, v1 - 20), "音量 -: %d -> %d" % (v1, v2))
    m = dev.expect(r"snd=(\d+)") if dev.send("o") is None else None
    snd = int(m.group(1))
    m = dev.expect(r"snd=(\d+)") if dev.send("o") is None else None
    snd2 = int(m.group(1))
    check(snd2 == (0 if snd == 1 else 1), "音效开关: %d -> %d" % (snd, snd2))

    # 摇晃防双触发逻辑自测（模拟动画阻塞后的假突刺）
    dev.send("j")
    m = dev.expect(r"shaketest (PASS|FAIL) \(1=(\d) 2=(\d) 3=(\d) 4=(\d)\)", 8)
    check(m.group(1) == "PASS", "摇晃防双触发自测: %s" % m.group(0).replace("[dice] ", ""))

    # 语音播报开关
    st = dev.state()
    v0 = st["vc"]
    dev.send("q")
    m = dev.expect(r"vc=(\d+)")
    v1 = int(m.group(1))
    dev.send("q")
    m = dev.expect(r"vc=(\d+)")
    v2 = int(m.group(1))
    check(v1 != v0 and v2 == v0, "播报开关: %d -> %d -> %d" % (v0, v1, v2))

    # 7. 题库导入
    def send_cards(dev, cards):
        for l in cards:
            dev.send(l + "\n")
            time.sleep(0.01)
        dev.send("END\n")

    dev.send("C")
    dev.expect(r"cards ready")
    send_cards(dev, ["T:测试真心话卡", "D:测试大冒险卡"])
    m = dev.expect(r"cards saved T=(\d+) D=(\d+)", 25)
    check(int(m.group(1)) == 1 and int(m.group(2)) == 1, "题库导入: T=1 D=1")
    set_mode(dev, 2)
    r = dev.roll()
    check(r["card"] and r["text"] in ("测试真心话卡", "测试大冒险卡"),
          "自定义题库抽卡: 「%s」" % r["text"])

    # 恢复默认题库
    cards = [l.strip() for l in open(CARDS_TXT, encoding="utf-8")
             if l.strip() and not l.startswith("#") and (l.startswith("T:") or l.startswith("D:"))]
    nT = sum(1 for l in cards if l.startswith("T:"))
    nD = sum(1 for l in cards if l.startswith("D:"))
    dev.send("C")
    dev.expect(r"cards ready")
    send_cards(dev, cards)
    m = dev.expect(r"cards saved T=(\d+) D=(\d+)", 30)
    check(int(m.group(1)) == nT and int(m.group(2)) == nD,
          "恢复默认题库: T=%d D=%d" % (nT, nD))

    # 8. 记分板翻页（4人 -> 2页: 排行 + 图表）
    set_mode(dev, 3)
    dev.send("f")
    m = dev.expect(r"page=(\d+)")
    p1 = int(m.group(1))
    dev.send("f")
    m = dev.expect(r"page=(\d+)")
    p0 = int(m.group(1))
    check(p1 == 1 and p0 == 0, "记分板翻页: 0 -> 1(图表) -> 0")

    # 9. 持久化
    dev.send("3")
    dev.expect(r"players=3")
    snap = dev.state()
    dev.send("Z")
    time.sleep(0.6)
    dev.reopen()
    time.sleep(2.2)
    st = dev.state()
    check(st["players"] == snap["players"] and st["cur"] == snap["cur"]
          and st["hist"] == snap["hist"] and st["vol"] == snap["vol"] and st["snd"] == snap["snd"]
          and st["sips"][:3] == snap["sips"][:3],
          "持久化: players=%d cur=%d vol=%d snd=%d hist=%d sips=%s"
          % (st["players"], st["cur"], st["vol"], st["snd"], st["hist"], st["sips"]))

    # 10. 设置页 / 自检页
    m = dev.expect(r"settings=1") if dev.send("s") is None else None
    m = dev.expect(r"settings=0") if dev.send("s") is None else None
    check(True, "设置页开关")
    dev.send("v")
    dev.expect(r"testpage")
    dev.expect(r"alive", 10, "heartbeat after test page")
    check(True, "自检页 + 心跳")
    time.sleep(4.2)

    # 11. 恢复默认
    # 自检页刚结束，串口可能吞字符：重试直到设备确认
    ok4 = False
    for _ in range(6):
        dev.send("4")
        try:
            dev.expect(r"players=4", 3)
            ok4 = True
            break
        except AssertionError:
            time.sleep(0.4)
    check(ok4, "恢复默认人数 4")

    okc = False
    for _ in range(6):
        dev.send("c")
        try:
            dev.expect(r"stats cleared", 3)
            okc = True
            break
        except AssertionError:
            time.sleep(0.4)
    check(okc, "清零统计")
    set_mode(dev, 0)
    st = dev.state()
    if st["vol"] != 40:
        for _ in range(5):
            dev.send("-" if st["vol"] > 40 else "+")
            m = dev.expect(r"vol=(\d+)")
            st["vol"] = int(m.group(1))
            if st["vol"] == 40:
                break
    if st["snd"] != 1:
        dev.send("o")
        dev.expect(r"snd=1")
    if st["vc"] != 1:
        dev.send("q")
        dev.expect(r"vc=1")
    dev.send("U")
    dev.expect(r"bpm=120")
    dev.send("m")
    st = dev.state()
    check(st["mode"] == 0 and st["players"] == 4 and st["cur"] == 0
          and all(v == 0 for v in st["sips"]) and st["hist"] == 0
          and st["vol"] == 40 and st["snd"] == 1 and st["vc"] == 1
          and st["app"] == 0 and st["bpm"] == 120, "恢复默认状态(主菜单)")

    dev.close()
    print("\n%s" % ("✅ 全部通过 (%d checks)" % passes if fails == 0
                    else "❌ 失败 %d / %d" % (fails, passes + fails)))
    return 0 if fails == 0 else 1

if __name__ == "__main__":
    try:
        sys.exit(main())
    except AssertionError as e:
        print("\n❌ 回归失败:", e)
        sys.exit(1)
    except KeyboardInterrupt:
        sys.exit(130)
