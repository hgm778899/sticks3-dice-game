# 🤖 JARVIS · StickS3 聚会小游戏 v3.4

M5Stack **StickS3 (K150)** 上的多功能聚会盒子：骰子喝酒、体感飞机大战、工具包、**语音控制 opencode**。

> ✅ v3.4 已烧录，回归测试 42 项全过。

---

## 🆕 v3.4 新增

- 📱 **手机桌面风主菜单（竖屏）**：渐变壁纸、状态栏（JARVIS + 电量）、2×2 彩色圆角应用图标（骰子/工具/飞机/语音）、图标下方名称、页点 + Home 指示条；选中白色双线描边
- ✈️ **飞机大战 v4**：
  - **武器等级**：击杀累积 40 分升 1 级（Lv1 单发 → Lv2 双发 → Lv3 三发），受击降回 Lv1，屏幕显示 Lv
  - **粒子爆炸**：击毁敌机/BOSS/被击中都有火花粒子
  - **BOSS 预警**：刷 BOSS 前闪烁 WARNING + 警报音
  - **BOSS 三套弹幕轮换**：五向扇 / 瞄准三连 / 七向扇
  - 受击红框闪屏、BOSS 击破金框闪屏
- ⚙️ **设置留在飞机大战**：暂停 → 长按 A 进设置（A调整 B换项 长按B返回）
- 🎙 语音链路实测通过：设备录音 1.5s → WAV 落盘 → whisper 转写（自动转简体）→ `opencode run`

## v3.2 回顾

- 主菜单、飞机暂停/BOSS/精英、工具包升级、骰子四模式、语音播报、外置题库

---

## 🕹 操作总表

| 操作 | 功能 |
| --- | --- |
| 摇一摇 | 骰子应用：掷骰 / 抽卡 |
| A 键（G11） | 主操作（掷骰/进入/调整/炸弹/录音…） |
| B 键短按 | 菜单换项 / 切换模式 / 工具换项 / 飞机暂停 / 语音返回 |
| B 键长按 | 应用内→主菜单；骰子/工具/菜单→设置 |
| A+B（骰子） | 跳过当前玩家 |
| A+B（飞机） | 按住 0.8 秒退出 |

### 飞机大战暂停
- 游戏中 **B** → 暂停
- 暂停中：**A** 继续 · **长按 A** 设置 · **B** 重开 · **长按 B** 回菜单

---

## 🎙 语音控制 opencode（新）

语音链路：**StickS3 麦克风 → USB 串口 → 电脑 whisper.cpp 转写 → `opencode run`**

### 设备端
1. 主菜单 → **语音输入** → 进入（麦克风预热约 1 秒）
2. **按住 A 说话**（中文，最长 6 秒），**松开 A** 发送
3. 屏幕显示「已发送 x.xs」

### 电脑端（一次性准备）

```bash
brew install whisper-cpp
pip3 install --user zhconv     # 繁体→简体
mkdir -p ~/.cache/whisper
curl -L -o ~/.cache/whisper/ggml-base.bin \
  https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin
```

> 本机已装好 whisper-cli、zhconv 和 ggml-base 模型（141MB），可直接用。

### 使用

```bash
python3 tools/jarvis.py          # 只转写并打印
python3 tools/jarvis.py --run    # 转写后直接执行 opencode run "<文本>"
python3 tools/jarvis.py --file voice.wav   # 转写本地文件
```

- 录音会自动保存到 `jarvis_voice/voice_*.wav`
- 换更大模型：`--model ~/.cache/whisper/ggml-large-v3.bin`（更准但更慢）

---

## 🏠 主菜单（竖屏像素风）

开机动画后进入：**JARVIS** 像素标题 → 骰子喝酒 / 工具包 / 飞机大战 / 语音输入。
B 换项、A 进入；选中项橙色双线框 + 箭头。

## ✈️ 飞机大战

- 竖屏 135×240，开局校准（保持水平 → 向右倾斜）
- 倾斜机身控制，甩动机身投炸弹
- 红色小兵 / 紫色精英（三连发）/ 橙色冲锋兵 / 每 70 分 BOSS（血条+五向弹幕）
- 道具 P 三向火力 / S 护盾 / H 回血 / B 炸弹
- 连击倍率 ×5、最高分持久化

## 🛠 工具包

- **秒表**：长按 A 计次（圈速）
- **水平仪**：长按 A 校准，实时角度读数
- **节拍器**：点按 A 测速（tap tempo），长按 A 重置

## 🍷 骰子喝酒

| 结果 | 惩罚 |
| --- | --- |
| 1-1 | 🍀 幸运！免喝一轮 |
| 6-6 | 👑 豹王！全场干杯 |
| 其他对子 | 喝点数口啤酒 |
| 非对子 3~5 / 6~9 / 10~12 | 红酒 1 口 / 啤酒 2 口 / 白酒 1 口 |

比大小、大冒险（题库可外置）、记分板（排行 + 16 轮走势图）、2-8 人轮转、中文语音播报。

---

## 🗂 自定义题库

编辑 `cards.txt`（`T:真心话` / `D:大冒险`）→ `python3 tools/upload_cards.py`

---

## 🔧 编译烧录

```bash
python3 StickS3_DiceGame/tools/gen_font.py    # 改了 .ino 文案后
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=cdc" \
  StickS3_DiceGame --output-dir StickS3_DiceGame/build
arduino-cli upload -p $(ls /dev/cu.usbmodem* | head -1) \
  --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=cdc" \
  StickS3_DiceGame --input-dir StickS3_DiceGame/build
```

---

## 🧪 测试回归（每次烧录必跑）

```bash
python3 tools/gen_font.py     # 改了 .ino 文案才需要
python3 tools/test_font.py    # ① 排版回归
python3 tools/test_device.py  # ② 设备回归 42 项
```

覆盖：开机动效后主菜单、菜单四项、工具包、语音应用（麦克风自测 8000 samples）、飞机暂停/继续/退出、掷骰、比大小、跳过、音量/音效/播报、摇晃自测、题库、图表、持久化。

---

## 🧩 技术说明

- **像素字体**：内置 5×7 点阵（J/A/R/V/I/S），用于 JARVIS 标题
- **语音采集**：ES8311 麦克风 16kHz/16bit，0.5s 分块双缓冲，PSRAM 环形录制（最长 6s）
- **串口协议**：`[jarvis] audio <samples> <rate>\n` + 原始 PCM；主机工具落盘 WAV
- **转写**：whisper.cpp（whisper-cli）`-l zh`；`--run` 直接调用 `opencode run`
- **飞机**：25×28 位图逐行 RLE 绘制；精英 25 分后三连发；BOSS 每 70 分
- **持久化**：NVS `players/cur/sips/vol/snd/vc/hsip/hwho/hn/hh/bpm/phi/lvx/lvy`

### 串口调试（115200）

| 命令 | 功能 |
| --- | --- |
| `r` / `b` | 掷骰 / 应用内切换 |
| `1`~`8` | 玩家人数 |
| `c` / `p` | 清零 / 打印状态 |
| `k` | 跳过玩家（骰子） |
| `m` / `n` / `e` / `d` | 主菜单 / 换项 / 进入 / 回骰子 |
| `t` / `w` / `W` | 工具切换 / 秒表开关 / 秒表清零 |
| `u` / `U` | BPM ± / 重置 |
| `+` `-` `o` `q` | 音量 ± / 音效 / 播报 |
| `f` / `s` / `v` | 翻页 / 设置页 / 自检页 |
| `j` / `i` | 摇晃自测 / 打印 IMU |
| `z` | 飞机暂停切换 |
| `V` / `a` | 麦克风自测 / 录 1.5s 并发送 |
| `C` | 题库导入 |

### 文件结构

```
StickS3_DiceGame/
├── StickS3_DiceGame.ino
├── cards.txt
├── cn_font.h / voice_data.h      # 生成
├── tools/
│   ├── gen_font.py / gen_voice.py
│   ├── test_font.py / test_device.py
│   ├── upload_cards.py
│   └── jarvis.py                 # 语音 → whisper → opencode
└── build/
```

### 小提示

- 竖屏（菜单/设置/飞机/语音）如果上下颠倒 → `setRotation(0)` 改 `2`
- 横屏（骰子/工具）如果颠倒 → `setRotation(1)` 改 `3`
- 电源：双击侧面电源键关机

---

## 📄 开源协议

[MIT](LICENSE) © 2026 尼克 (hgm778899)
