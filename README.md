# 🎲 StickS3 聚会盒子 v3.13

M5Stack **StickS3 (K150)** 上的多功能聚会设备：骰子喝酒、体感飞机大战、工具包、**语音控制 opencode**。

> ✅ v3.13：主菜单显示时间（主机同步）；语音提示更明确（USB 即插即用，无需蓝牙）；回归 47 项全过。

---

## 🆕 v3.11 变更

- ⏱ **去掉开机动画**：开机直接进入主菜单
- 📋 **菜单顺序**：骰子喝酒 → 飞机大战 → 语音输入 → **工具包（最后）**
- ✈️ **飞机大战升级**：
  - **僚机**：50 分解锁，左右各一架、每 0.3 秒双发
  - **炸弹冲击波**：炸弹释放时金色扩散波纹
  - **道具磁吸**：40px 内道具自动吸向飞机
  - **波次横幅**：「第 N 波」提示（每 40 分）
  - 命中敌机出现白色火花（非击杀也有打击感）
- 🎙 **语音输入升级**：主机转写完成后回传文本，**屏幕上直接显示「识别结果」**（两行）
- 🐛 修复：飞机长按 B 退出后误开骰子设置（按键透传）

## 🆕 v3.10 修复

- 🐛 **飞机大战长按 B 误开骰子设置**：长按 B 退出飞机时手指仍按着 B，回到主循环立刻触发"菜单长按 B → 设置"。已加退出抑制，松手才会重新响应
- 🎨 **主菜单改骰子同款风格**：纯黑底 + 深色渐变顶栏 + 金色分隔线 + 金色选中条；不再出现白底
- ℹ️ 设置入口说明：骰子设置（主菜单长按 B，页面右上标注「骰子」）；飞机设置（飞机暂停 → 长按 A，标注「飞机」）

## 🆕 v3.9 变更

- 🧼 **主菜单极简化**：深色纯底、细线图标、左侧青色指示条、细分隔线；去掉彩色磁贴与页点，B 换项 / A 进入
- ⚙️ **修复：飞机大战设置不再显示骰子选项**
  - 骰子设置（菜单里长按 B / 串口 s）：玩家人数 / 音量 / 音效 / 播报
  - 飞机设置（飞机暂停 → 长按 A）：**难度（简单/普通/困难）** / 音量 / 音效 / 播报
  - 设置页右上角标注当前上下文「骰子 / 飞机」
- ✈️ **飞机大战迭代**：
  - 难度联动：简单（刷怪慢/敌机慢/BOSS 血少）· 普通 · 困难（刷怪快/敌机快/BOSS 血多）
  - **击杀飘分**：「+N」浮字反馈
  - **三机编队**：随机刷出横向三连小队
  - 结算显示**生存时间**「生存 Ns」
- ✅ 保留：诺基亚牵手开机、无品牌字样、语音链路

## 功能回顾

- 飞机大战 v4：武器等级 Lv1-3、粒子爆炸、BOSS 预警 + 三套弹幕、暂停菜单
- 语音 → whisper → `opencode run`
- 骰子四模式、2-8 人轮转、中文语音播报、外置题库、记分板走势图

---

## 🕹 操作总表

| 操作 | 功能 |
| --- | --- |
| 摇一摇 | 骰子：掷骰 / 抽卡 |
| A 键（G11） | 主操作（掷骰/进入/调整/炸弹/录音…） |
| B 短按 | 菜单换项 / 切换模式 / 工具换项 / 飞机暂停 / 语音返回 |
| B 长按 | 应用内→主菜单；骰子/工具/菜单→设置 |
| A+B（骰子） | 跳过当前玩家 |
| A+B（飞机） | 按住 0.8 秒退出 |

### 飞机暂停
**B** 暂停 → **A** 继续 · **长按 A** 设置 · **B** 重开 · **长按 B** 回菜单

---

## 🎙 语音输入 → opencode（怎么用才有效）

> ⚠️ 语音识别在**电脑**上完成：设备只负责录音并通过 **USB** 发送（**不需要蓝牙**）。**电脑上必须运行 bridge 脚本**，否则设备只会显示「已发送」而没有结果。

### 一键启动（双击）
在 Finder 里双击 `tools/voice_bridge.command`（会打开终端运行）。

### 或命令行
```bash
python3 tools/voice_bridge.py          # 转写 + 自动复制到剪贴板
python3 tools/voice_bridge.py --run    # 转写后直接 opencode run "<文本>"
python3 tools/voice_bridge.py --file x.wav
```

### 设备端
1. 主菜单 → 语音输入 → 屏幕应显示「**电脑已连接**」（没显示就先启动 bridge）
2. 靠近设备、**按住 A 说话**（说完再松手，最长 6 秒）
3. 松手后：设备显示「转写中…」→「识别结果」
4. 电脑上文字已复制到剪贴板，直接 **Cmd+V** 粘贴进 opencode；或使用 `--run` 自动执行

### 已做的优化
- 主机心跳握手：设备显示「电脑已连接 / 未连接 + 启动提示」
- 收到音频立即回执 → 设备显示「转写中…」
- 识别结果回传设备屏幕（两行显示）
- **音量归一化** + 中文提示词，提升识别率
- 自动 `pbcopy`，可直接粘贴

---

## 🎙 语音控制 opencode（技术细节）

**设备**：主菜单 → 语音输入 → 按住 A 说话（≤6 秒）→ 松开发送。

**电脑**（已装好 whisper-cli / zhconv / ggml-base 模型）：

```bash
python3 tools/voice_bridge.py          # 只转写
python3 tools/voice_bridge.py --run    # 转写后 opencode run "<文本>"
python3 tools/voice_bridge.py --file x.wav
```

录音保存在 `voice_clips/`（已加入 .gitignore）。

---

## 🏠 主菜单

状态栏（信号格 + 电量）→ 2×2 图标：骰子喝酒 / 工具包 / 飞机大战 / 语音输入。
B 换项、A 进入；选中白色双线框 + 页点联动。

## ✈️ 飞机大战

竖屏 135×240；开局校准（保持水平 → 向右倾斜）；倾斜控制 + 甩动炸弹；
武器 Lv1-3；小兵/精英/冲锋兵/BOSS（预警 + 五向扇/瞄准三连/七向扇）；道具 P/S/H/B；最高分持久化。

## 🛠 工具包

秒表（计次）/ 水平仪（校准+角度）/ 节拍器（tap tempo）。

## 🍷 骰子喝酒

1-1 幸运免喝 · 6-6 豹王全场干杯 · 对子喝点数口啤酒 · 非对子按点数和（红酒1/啤酒2/白酒1）。
比大小、大冒险、记分板、语音播报、2-8 人轮转。

---

## 🗂 自定义题库

编辑 `cards.txt` → `python3 tools/upload_cards.py`

---

## 🔧 编译烧录

```bash
python3 StickS3_DiceGame/tools/gen_font.py
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=cdc" \
  StickS3_DiceGame --output-dir StickS3_DiceGame/build
arduino-cli upload -p $(ls /dev/cu.usbmodem* | head -1) \
  --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=cdc" \
  StickS3_DiceGame --input-dir StickS3_DiceGame/build
```

## 🧪 测试回归

```bash
python3 tools/test_font.py
python3 tools/test_device.py   # 42 项
```

---

## 🧩 技术说明

- 字库：GB2312 一级 + .ino 扫描，比例字距
- 语音：ES8311 16kHz，0.5s 分块双缓冲，PSRAM 环形录制
- 串口：`[voice] audio <samples> <rate>` + PCM
- NVS：`players/cur/sips/vol/snd/vc/hsip/hwho/hn/hh/bpm/phi/lvx/lvy`

### 串口调试（115200）

`r` `b` `1-8` `c` `p` `k` `m` `n` `e` `d` `t` `w` `W` `u` `U` `+` `-` `o` `q` `f` `s` `v` `j` `i` `z` `V` `a` `C`

### 文件结构

```
StickS3_DiceGame/
├── StickS3_DiceGame.ino
├── cards.txt
├── cn_font.h / voice_data.h
├── tools/ (gen_font, gen_voice, test_font, test_device, upload_cards, voice_bridge)
└── build/
```

### 小提示

- 竖屏（菜单/设置/飞机/语音）如上下颠倒 → `setRotation(0)` 改 `2`
- 横屏（骰子/工具）如颠倒 → `setRotation(1)` 改 `3`
- 电源：双击侧面电源键关机

---

## 📄 开源协议

[MIT](LICENSE) © 2026 尼克 (hgm778899)
