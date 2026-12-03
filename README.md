# 🎲 StickS3 骰子喝酒小游戏 v2.3

M5Stack **StickS3 (K150)** 上的喝酒助兴神器：摇骰子、比大小、抽大冒险，多人轮转、自动记账、中文语音播报。

> ✅ v2.3 已烧录，回归测试 24 项全过。

---

## 🆕 v2.3 新增：中文语音播报

掷骰结果会**直接念出来**，比如「玩家二，喝两口啤酒」「豹王，全场干杯」「玩家一赢，玩家二喝一口」「跳过，轮到玩家三」——不用盯屏幕。

- **离线预录拼接**：26 个中文语音片段（Tingting 生成），按需拼接，无需联网、零延迟
- **异步播放**：播报时游戏照常操作，下一句自动打断上一句
- **PSRAM 缓冲**：运行时拼句存在 8MB PSRAM 里，不占主内存
- **跟随设置**：音量、播报开关统一控制（设置页第 4 项）
- 播报内容：玩家名 / 口数 / 酒种 / 幸运免喝 / 豹王干杯 / 平局 / 胜负 / 抽卡类型 / 跳过

## v2.2 功能

- 🗂 **题库外置 SPIFFS**：`/cards.txt`，`tools/upload_cards.py` 串口导入，免重新编译（字库覆盖 GB2312 一级字集）
- ⏭ **跳过当前玩家**：同时按 **A+B**
- 📊 **记分板历史图表**：近 16 轮走势
- 🔉 **音量 & 音效**：0-100%（步进 20%，默认 40%）
- 🐛 修复：摇晃双触发、题库导入截断、音量默认值

## 玩法一览

| 模式 | 说明 |
| --- | --- |
| 摇骰喝酒 | 摇一摇/按A掷两骰：1-1 幸运免喝 · 6-6 豹王全场干杯 · 对子喝点数口啤酒 · 非对子按点数和（3-5 红酒1口 / 6-9 啤酒2口 / 10-12 白酒1口） |
| 比大小 | 当前玩家 vs 下一位（左骰青框=当前，右骰红框=下一位），输家喝 1 口 |
| 大冒险 | 随机抽真心话/大冒险卡（题库可换） |
| 记分板 | 排行 + 近16轮走势图；短按A翻页，长按A清零 |

---

## 🕹 操作

| 操作 | 功能 |
| --- | --- |
| 摇一摇 | 掷骰 / 抽卡 |
| A 键（G11） | 掷骰 / 抽卡；记分板：翻页（短）/ 清零（长按） |
| B 键（G12） | 短按：切换模式；**长按：设置** |
| **A+B** 同时按 | **跳过当前玩家** |
| 设置页 | A 调整当前项 · B 短按换项 · B 长按返回 |

---

## 🗂 自定义题库（免编译）

1. 编辑 `StickS3_DiceGame/cards.txt`（UTF-8）：
   ```
   T:你的真心话内容
   D:你的大冒险内容
   ```
   - `T:` 真心话，`D:` 大冒险，`#` 注释；单卡建议 ≤24 字；各最多 32 张
2. 导入：`python3 tools/upload_cards.py`
3. 设备显示「导入题库」，完成后抽卡即用。

---

## 🎙 语音片段（改动需重新编译）

语音文本在 `tools/gen_voice.py` 的 `CLIPS` 表里（顺序必须与固件 `VoiceId` 一致）：

```bash
python3 tools/gen_voice.py     # 重新生成 voice_data.h（约 30s）
# 然后正常编译烧录
```

> 依赖 macOS 自带 Tingting 语音；片段 16kHz/16bit 单声道，总计约 490KB flash。

---

## 🔧 编译烧录

```bash
python3 StickS3_DiceGame/tools/gen_font.py    # 改了 .ino 文案后
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=cdc" \
  StickS3_DiceGame --output-dir StickS3_DiceGame/build
arduino-cli upload -p /dev/cu.usbmodem101 --fqbn "esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=default_8MB,CDCOnBoot=cdc" \
  StickS3_DiceGame --input-dir StickS3_DiceGame/build
```

> 烧录失败：长按电源键至绿灯闪烁（下载模式）再试。

---

## 🧪 测试回归（每次烧录前必跑）

```bash
python3 tools/gen_font.py     # 改了 .ino 文案才需要
python3 tools/test_font.py    # ① 排版回归
python3 tools/test_device.py  # ② 设备回归 24 项
```

| 脚本 | 覆盖 |
| --- | --- |
| `test_font.py` | 字形不越宽、字符全覆盖、24px 界面字全有、卡牌换行、判决宽度 |
| `test_device.py` | 开机/SPIFFS/题库、掷骰×4、比大小×3+2人局、跳过、音量/音效/播报、摇晃自测、题库导入+抽卡+恢复、翻页图表、持久化、设置页、自检页 |

输出全 ✅ 才算通过。`tools/layout_preview.png` 可目检排版。

---

## 🧩 技术说明

- **字库**：`.ino` 扫描 + GB2312 一级字集；16px 全量、24px 仅界面固定文案；比例字距
- **题库**：SPIFFS `/cards.txt`（T:/D: 行），串口协议 `C` → 行 → `END`
- **语音**：`voice_data.h`（26 片段 BLOB + 偏移表），运行时拼接到 PSRAM 后 `Speaker.playRaw`
- **持久化**：NVS `players/cur/sips/vol/snd/vc/hsip/hwho/hn/hh`
- **防误触**：开机 2.2s 输入锁；摇晃基准重置 + 1s 冷却 + 单帧限幅；A+B 组合键与长按互斥

### 串口调试（115200）

| 命令 | 功能 |
| --- | --- |
| `r` / `b` | 掷骰 / 切模式 |
| `1`~`8` | 设玩家人数 |
| `c` / `p` | 清零 / 打印状态 |
| `k` | 跳过当前玩家 |
| `+` / `-` / `o` | 音量 +/- / 音效开关 |
| `q` | 播报开关 |
| `f` | 记分板翻页 |
| `j` | 摇晃防双触发自测 |
| `s` | 设置页开关 |
| `v` | 屏幕自检页（4s） |
| `C` | 题库导入模式 |

### 文件结构

```
StickS3_DiceGame/
├── StickS3_DiceGame.ino   # 主程序
├── cards.txt              # 题库（可编辑, upload_cards.py 导入）
├── cn_font.h              # 比例字库（脚本生成）
├── voice_data.h           # 语音片段（脚本生成）
├── platformio.ini
├── tools/
│   ├── gen_font.py        # 字库生成
│   ├── gen_voice.py       # 语音生成
│   ├── test_font.py       # 排版回归
│   ├── test_device.py     # 设备回归
│   ├── upload_cards.py    # 题库导入
│   └── *.png              # 预览图
└── build/
```

### 小提示

- 屏幕上下颠倒 → `setup()` 中 `setRotation(1)` 改 `3`
- 电源：双击侧面电源键关机
- 改规则：`resolveRoll()` / `resolveDuel()` / `CARDS_TRUTH` / `CARDS_DARE` / `gen_voice.py` 的 `CLIPS`

---

## 📄 开源协议

[MIT](LICENSE) © 2026 尼克 (hgm778899)
