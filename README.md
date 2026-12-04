# 🎲 StickS3 小盒子 v4.2

> M5Stack StickS3（ESP32-S3）：骰子喝酒 + 网络收音机 + 工具包。
> 黑底极简 UI，开机直进菜单，左上角时间，右上角电量。

---

## 📱 主菜单

3 个应用，图标 + 名称，**无底色**，橙色描边表示选中：

```
09:41                88% 🔋
┌─────────────────────────┐
│  🎲  骰子喝酒            │
├─────────────────────────┤
│  📻  收音机        ←选中 │
├─────────────────────────┤
│  🛠  工具包              │
└─────────────────────────┘
A 进入                 B 换项
```

- **A** 进入 · **B** 换项 · **长按 B** 设置
- 菜单是**注册表驱动**的：

```cpp
static const MenuApp MENU_APPS[] = {
  { "骰子喝酒", 0, enterDiceApp },
  { "收音机",   1, enterRadioApp },
  { "工具包",   2, enterToolsApp },
};
```

加应用 = 加一行 + 一个进入函数 + 一个图标。
≤3 项显示三行大卡；>4 项自动变 2×2 宫格 + 翻页点。

---

## 📻 网络收音机

- **记住最多 5 个 WiFi**（NVS，最新在前，超出淘汰最旧）
- 进应用扫描并自动连**信号最好的已知网络**，失败每 12 秒重扫
- 电台列表 `stations.txt`（`名称|URL`，支持 HTTP/HTTPS、MP3/AAC/HLS）
- 屏幕：台名 / 状态 / 码率 / ICY 标题（超长跑马灯）/ **15 段 VU 电平** / 音量
- 按键：**A** 播放暂停（**长按 A** 调音量 20→100）· **B** 换台 · **长按 B** 返回
- 首次配网：屏幕按提示 **A** 开热点 `M5Stick3-XXXX` → 手机开 `192.168.4.1` 填 WiFi

```bash
python3 tools/upload_stations.py          # 上传电台列表
python3 tools/set_wifi.py "SSID" "密码"   # 也可命令行配网
```

> 音频缓冲约 640KB，全在 **8MB PSRAM**；不写 flash，离开应用自动释放。

---

## 🍷 骰子喝酒

1-1 幸运免喝 · 6-6 豹王全场干杯 · 对子喝点数口啤酒 · 非对子按点数和（红酒1/啤酒2/白酒1）。
比大小、大冒险、记分板走势图、语音播报、2-8 人轮转、A+B 跳过。

## 🛠 工具包

秒表（计次）/ 水平仪（校准 + 角度）/ 节拍器（tap tempo）。

---

## 🕒 时间

- 顶栏 HH:MM，**纯白点阵**
- 来源：RX8130 RTC（本机未检测到，自动退回 NVS 上次同步）→ 主机 `[time]` 同步
- `python3 tools/sync_time.py` 一次性同步；`voice_bridge.py` 运行时会每 30 秒同步

---

## 🔧 编译烧录

```bash
cd StickS3_DiceGame
python3 tools/gen_font.py

FQBN="esp32:esp32:esp32s3:FlashSize=8M,PSRAM=opi,PartitionScheme=custom,CDCOnBoot=default,USBMode=default"
arduino-cli compile --fqbn "$FQBN" . --output-dir build
arduino-cli upload -p $(ls /dev/cu.usbmodem* | head -1) --fqbn "$FQBN" . --input-dir build
```

- 自定义分区 `partitions.csv`：**app 4MB / SPIFFS 3.9MB**（音频库较大）
- 只改应用时建议只写 app 区，保留 NVS（WiFi/设置）和 SPIFFS（题库/电台）：

```bash
esptool --port … --before no_reset --after hard_reset write_flash 0x10000 build/StickS3_DiceGame.ino.bin
```

### 进入下载模式

1. 串口发 `D`（固件会调用 `usb_persist_restart(RESTART_BOOTLOADER)`）
2. 或长按侧面电源键直到绿灯闪烁

> 写完固件后若仍停在下载模式：双击电源关机、单击开机。

---

## 🧪 回归

```bash
python3 tools/test_font.py
python3 tools/test_device.py     # 42 项
```

---

## 🧩 技术说明

- 字库：GB2312 一级 + `.ino` 扫描；点阵 `pxfont.h`（5×7）用于时间/电量/码率
- 显示：收音机用 PSRAM 画布双缓冲，避免闪屏
- 音频：`ESP32-audioI2S` 驱动 ES8311（数据脚 G14 / BCLK G17 / LRCK G15 / MCLK G18）
  - `Speaker.end()` 会关功放，需手动拉高 M5PM1 0x11 bit3
- USB：TinyUSB CDC（`USBCDC cdcSerial`）
- NVS：`players/cur/sips/vol/snd/vc/hsip/hwho/hn/hh/bpm/lvx/lvy/clk/wn/s0..s4/p0..p4/rch`

### 串口命令

- 骰子：`r` `b` `1-8` `c` `p` `k` `m` `n` `e` `d` `t` `w` `W` `u` `U` `+` `-` `o` `q` `f` `s` `v` `j` `i` `z` `C`
- 收音机：`R` 进入（不自动播放）· `P` 开配网热点
- 系统：`I` 信息 · `Z` 重启 · `D` 进下载模式
- 下行：`[time] YYYY-MM-DD HH:MM:SS` · `[wifi] SSID|PASS` · `[stations] … [end]`

### 文件结构

```
StickS3_DiceGame/
├── StickS3_DiceGame.ino
├── pxfont.h                 # 5x7 点阵
├── partitions.csv           # app 4MB / SPIFFS 3.9MB
├── stations.txt             # 电台列表
├── cards.txt
├── cn_font.h / voice_data.h
├── tools/ (gen_font, gen_voice, test_font, test_device, upload_cards,
│           upload_stations, set_wifi, sync_time, preview_*)
└── build/
```

---

## 📄 开源协议

MIT
