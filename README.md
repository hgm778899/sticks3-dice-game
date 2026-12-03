# 🎲 StickS3 聚会盒子 v4.0

> M5Stack StickS3（ESP32-S3）聚会小工具：骰子喝酒 + MBTI + NFC + USB 语音棒 + 工具包。
> 深色极简 UI，开机直进主菜单，左上角显示时间（电脑端可同步）。

> ✅ v4.0：移除飞机大战与旧语音输入；新增「口袋先知 MBTI / GroveNFC 读写 / USB 语音输入棒」；回归全过。

---

## 🆕 v4.0 变更

- ✂️ 移除：飞机大战、旧「语音输入」
- 🔮 **口袋先知**：16 题 MBTI，出 4 字类型 + 中文昵称 + 解读 + 四轴倾向条，结果掉电保存
- 📡 **NFC 读写**：Grove NFC（WS1850S / MFRC522 兼容，I2C 0x28）读 UID、读 NDEF 文本、写一条演示文本；没接模块时安全降级提示
- 🎙 **语音输入棒**：设备同时枚举为 **USB 麦克风 + HID 键盘**
  - 按住 A 录音，PCM 实时推给电脑的「USB 麦克风」
  - 同时通过串口发给主机脚本做 whisper 转写（更准）
  - 按 B 通过 HID 发送 **Cmd+V**，把剪贴板内容直接粘到当前窗口
- 🏠 主菜单 5 项：骰子喝酒 / 口袋先知 / NFC 读写 / 语音输入棒 / 工具包

---

## 🕹 操作总表

| 操作 | 功能 |
| --- | --- |
| 摇一摇 | 骰子：掷骰 / 抽卡 |
| A 短按 | 主操作（掷骰 / 进入 / 调整 / 读卡 / 录音…） |
| A 长按 | NFC：写入文本；骰子记分板：清零；工具：校准/计次 |
| B 短按 | 菜单换项 / 骰子换模式 / MBTI 选下 / 语音棒粘贴 / 工具换项 |
| B 长按 | 应用内 → 主菜单；菜单 → 设置 |
| A+B（骰子） | 跳过当前玩家 |

### 各应用按键

- **口袋先知**：A 选上面，B 选下面；结果页 A 重测；长按 B 退出
- **NFC 读写**：A 读卡；长按 A 写入演示文本；B 清屏；长按 B 退出
- **语音输入棒**：按住 A 说话，松开发送；B 发送 Cmd+V；长按 B 退出

---

## 🔮 口袋先知（MBTI）

- 16 题，四个维度各 4 题：E/I、S/N、T/F、J/P
- 结果页：类型码（如 `INTJ`）、中文昵称、四轴倾向条、简短解读
- 结果存 NVS（`mbti`），重启后仍显示上次结果

---

## 📡 NFC 读写（需要 Grove NFC 模块）

硬件：M5 **Grove NFC**（WS1850S，MFRC522 寄存器兼容）接 StickS3 的 **PORT.A**。

| StickS3 Grove | 引脚 |
| --- | --- |
| SDA | G9 |
| SCL | G10 |
| 3V3 / GND | 对应 |

- I2C 地址 `0x28`，寄存器访问：`(reg<<1)` 写、`(reg<<1)|0x80` 读
- 支持：REQA + 防冲突读 UID（4 字节 Mifare / 7 字节 NTAG）
- NTAG：读第 4 页起的 NDEF 文本记录；长按 A 写入一条 `M5StickS3` 文本记录
- 未检测到模块时显示「未检测到模块 / 接 Grove 口 (PORT.A SDA9 SCL10)」，不会卡死

> 没有 NFC 模块也能进应用，只是显示未检测到。

---

## 🎙 语音输入棒（USB 麦 + HID 键盘）

设备通过 **TinyUSB 复合设备**同时提供：

1. **USB 麦克风**（16 kHz / 16-bit / 单声道）——电脑「声音输入」里会出现 `M5 Voice Stick`
2. **HID 键盘**——按 B 发送 `Cmd+V`（macOS）
3. 串口（USB-Serial-JTAG）——控制台与主机脚本通道

### 用法 A：任意录音软件

主菜单 → 语音输入棒 → 在电脑上选 `M5 Voice Stick` 作为输入 → 按住 A 说话。
（录音软件、会议、系统听写都可以直接用。）

### 用法 B：whisper 转写 + 自动粘贴

```bash
python3 tools/voice_bridge.py          # 转写并复制到剪贴板
```

1. 先启动 bridge（设备右上角圆点变绿）
2. 按住 A 说话，松手
3. 屏幕显示「转写中…」→「识别结果」，电脑剪贴板已就绪
4. 按设备 **B 键** → 自动 `Cmd+V` 粘贴到当前窗口

> 转写在电脑上完成（whisper.cpp）。设备本身不联网、不做识别。

---

## 🏠 主菜单

- 顶栏：**时间 HH:MM** + 电量；时间可由主机 `[time] HH:MM` 同步（bridge 每 30 秒发一次；或 `python3 tools/sync_time.py`）；未同步时用编译时间兜底
- 5 项列表：骰子喝酒 / 口袋先知 / NFC 读写 / 语音输入棒 / 工具包
- B 换项、A 进入；长按 B 打开设置

## 🛠 工具包

秒表（计次）/ 水平仪（校准 + 角度）/ 节拍器（tap tempo）。

## 🍷 骰子喝酒

1-1 幸运免喝 · 6-6 豹王全场干杯 · 对子喝点数口啤酒 · 非对子按点数和（红酒1/啤酒2/白酒1）。
比大小、大冒险、记分板、语音播报、2-8 人轮转。

---

## 🗂 自定义题库

编辑 `cards.txt` → `python3 tools/upload_cards.py`

---

## 🔧 编译烧录

> ⚠️ v4.0 起串口不再用「USB-Serial-JTAG」，而是和麦克风/键盘一起组成 **TinyUSB 复合设备**（CDC + UAC + HID）。
> 因此必须用 **`CDCOnBoot=default`（Disabled）+ `USBMode=default`**，并在代码里自己 `USB.begin()`。
> ESP32-S3 的 USB-Serial-JTAG 与 TinyUSB 共用同一个 USB PHY，不能同时开。

```bash
cd StickS3_DiceGame
python3 tools/gen_font.py

FQBN="esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=default,USBMode=default"
arduino-cli compile --fqbn "$FQBN" . --output-dir build
arduino-cli upload -p $(ls /dev/cu.usbmodem* | head -1) --fqbn "$FQBN" . --input-dir build
```

## 🧪 测试回归

```bash
python3 tools/test_font.py
python3 tools/test_device.py
```

---

## 🧩 技术说明

- 字库：GB2312 一级 + `.ino` 扫描，比例字距（16px 正文 / 24px 标题）
- 语音播报：ES8311 预录片段拼接，离线即时
- NFC：`M5.Ex_I2C`（Grove SDA9/SCL10），MFRC522 寄存器映射
- USB：自建 `USBCDC` + `USBAudioCard`（UAC1 麦克风）+ `USBHIDKeyboard` 复合；`USB.begin()` 在 setup 统一启动
- NVS：`players/cur/sips/vol/snd/vc/hsip/hwho/hn/hh/bpm/mbti/lvx/lvy`

### 串口调试（115200）

- 骰子：`r` `b` `1-8` `c` `p` `k` `m` `n` `e` `d` `t` `w` `W` `u` `U` `+` `-` `o` `q` `f` `s` `v` `j` `i` `z` `V` `a` `C`
- 新应用：`Y` 开始 MBTI · `y` 选 A · `x` 选 B · `N` NFC · `M` 语音棒 · `h` HID 粘贴 · `Z` 重启
- 主机下行：`[time] HH:MM` · `[host]` · `[ack]` · `[text] …`

### 文件结构

```
StickS3_DiceGame/
├── StickS3_DiceGame.ino
├── cards.txt
├── cn_font.h / voice_data.h
├── tools/ (gen_font, gen_voice, test_font, test_device, upload_cards, voice_bridge, sync_time)
└── build/
```

### 小提示

- 竖屏（菜单/设置/MBTI/NFC/语音棒）如上下颠倒 → `setRotation(0)` 改 `2`
- 横屏（骰子/工具）如颠倒 → `setRotation(1)` 改 `3`
- 电源：双击侧面电源键关机
- USB 无响应时：拔插一次即可恢复（固件不会损坏硬件）

---

## 📄 开源协议

MIT
