# 🎲 StickS3 聚会盒子 v3.7

M5Stack **StickS3 (K150)** 上的多功能聚会设备：骰子喝酒、体感飞机大战、工具包、**语音控制 opencode**。

> ✅ v3.7 已编译；回归测试 42 项（烧录后验证）。

---

## 🆕 v3.7 变更

- 🎨 **全局拟物仿真风格**：
  - 主菜单：手机桌面布局（状态栏信号+电量、2×2 拟物图标：立体骰子/金属工具箱/白色战机/金属麦克风、选中白色双线框、页点 + Home 条）
  - 骰子：绿色毛毡桌面、木纹顶栏、象牙渐变立体骰子（凹影/光点）、黄铜浮雕判决板、纸卡牌
  - 工具：金属表壳绿色 LCD 秒表、金属圈玻璃水平仪、木质节拍器（摆杆随节拍摆动）
  - 飞机大战：金属仪表 HUD + 机身金属边框
  - 设置/语音：拉丝金属面板 + 浮雕文字
- 🚫 **移除品牌字样**：开机、菜单、语音页不再出现该名称
- 📴 开机动画：**诺基亚牵手**（浅色 LCD、双手靠拢、指尖火花、显示「已连接」）
- 🛠 设置只保留在飞机大战暂停（长按 A）
- 🎙 语音桥接工具改名 `tools/voice_bridge.py`，串口协议前缀 `[voice]`

## v3.4 回顾

- 飞机大战 v4：武器等级 Lv1-3、粒子爆炸、BOSS 预警 + 三套弹幕、受击红闪/击破金闪
- 语音链路：设备录音 → WAV → whisper 转写（自动简体）→ `opencode run`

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

## 🎙 语音控制 opencode

链路：**StickS3 麦克风 → USB 串口 → 电脑 whisper.cpp 转写 → `opencode run`**

### 设备端
1. 主菜单 → **语音输入** → 进入（预热约 1 秒）
2. **按住 A 说话**（中文，最长 6 秒），**松开 A** 发送
3. 屏幕显示「已发送 x.xs」

### 电脑端（本机已装好）

```bash
brew install whisper-cpp        # 已装
pip3 install --user zhconv      # 已装（繁→简）
# 模型：~/.cache/whisper/ggml-base.bin（141MB，已下载）
```

### 使用

```bash
python3 tools/voice_bridge.py          # 只转写并打印
python3 tools/voice_bridge.py --run    # 转写后直接 opencode run "<文本>"
python3 tools/voice_bridge.py --file voice.wav
```

- 录音自动保存到 `voice_clips/`（历史目录名，可改 `--outdir`）

---

## 🏠 主菜单（手机桌面 · 拟物图标）

状态栏（信号格 + 电量）→ 2×2 图标：骰子喝酒 / 工具包 / 飞机大战 / 语音输入。
B 换项、A 进入；选中项白色双线框 + 页点联动 + Home 指示条。

## ✈️ 飞机大战

- 竖屏 135×240，开局校准（保持水平 → 向右倾斜）
- 倾斜机身控制，甩动机身投炸弹
- 武器等级 Lv1-3（受击降级）、粒子爆炸、连击倍率
- 敌人：小兵 / 精英（三连发）/ 冲锋兵 / BOSS（预警 + 五向扇、瞄准三连、七向扇轮换）
- 道具 P 三向火力 / S 护盾 / H 回血 / B 炸弹
- 最高分持久化

## 🛠 工具包（拟物）

- **秒表**：金属表壳绿色 LCD，长按 A 计次
- **水平仪**：金属圈玻璃腔，长按 A 校准，角度读数
- **节拍器**：木质琴身 + 摆动摆杆，点按 A 测速

## 🍷 骰子喝酒（毛毡酒桌）

| 结果 | 惩罚 |
| --- | --- |
| 1-1 | 🍀 幸运！免喝一轮 |
| 6-6 | 👑 豹王！全场干杯 |
| 其他对子 | 喝点数口啤酒 |
| 非对子 3~5 / 6~9 / 10~12 | 红酒 1 口 / 啤酒 2 口 / 白酒 1 口 |

比大小、大冒险（题库外置）、记分板（排行 + 16 轮走势图）、2-8 人轮转、中文语音播报。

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

## 🧪 测试回归

```bash
python3 tools/gen_font.py     # 改了 .ino 文案才需要
python3 tools/test_font.py    # ① 排版回归
python3 tools/test_device.py  # ② 设备回归 42 项
```

---

## 🧩 技术说明

- **拟物组件**：`bevelPanel()`（投影/渐变/高光）、`cnDrawEmb()`（浮雕文字）、`drawMetalBg()`（拉丝金属）、`drawFeltBg()`（毛毡）
- **字库**：GB2312 一级 + .ino 扫描，16px 全量 / 24px 界面文案，比例字距
- **语音采集**：ES8311 16kHz/16bit，0.5s 分块双缓冲，PSRAM 环形录制（最长 6s）
- **串口协议**：`[voice] audio <samples> <rate>\n` + 原始 PCM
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
│   └── voice_bridge.py           # 语音 → whisper → opencode
└── build/
```

### 小提示

- 竖屏（菜单/设置/飞机/语音）如果上下颠倒 → `setRotation(0)` 改 `2`
- 横屏（骰子/工具）如果颠倒 → `setRotation(1)` 改 `3`
- 电源：双击侧面电源键关机

---

## 📄 开源协议

[MIT](LICENSE) © 2026 尼克 (hgm778899)
