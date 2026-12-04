/*
 * ─────────────────────────────────────────────────────────────
 *  StickS3 骰子喝酒 · v4.2
 * ─────────────────────────────────────────────────────────────
 *
 *  硬件 : M5Stack StickS3 (K150)
 *         ESP32-S3 / ST7789P3 135x240 / BMI270 IMU
 *         KEY1=G11(BtnA) / KEY2=G12(BtnB) / ES8311 扬声器
 *
 *  应用 :
 *    · 骰子喝酒  摇一摇或按A掷两颗骰，按规则喝酒，轮流坐庄
 *    · 语音输入棒 USB 麦克风 + HID 键盘（录音经主机转写，B 键 Cmd+V 粘贴）
 *    · 工具包    秒表 / 水平仪 / 节拍器
 *    · A+B 组合键 跳过当前玩家（骰子）
 *    · B 短按 切换 / B 长按 设置或返回
 *
 *  v4.2 变更 :
 *    · 移除飞机大战、旧语音输入
 *    · USB 语音棒改为 m5mic 风格 UI（USB 麦克风 + HID 键盘）
 *    · 主菜单 5 项，保留时间与电池显示
 *
 *  v2.2 新增 :
 *    · 题库外置 SPIFFS (/cards.txt)，串口工具导入，免重新编译
 *    · 记分板历史图表（近 16 轮）
 *    · 音量(0-100%) / 音效开关，掉电保存
 *    · A+B 跳过当前玩家
 * ─────────────────────────────────────────────────────────────
 */

#include <M5Unified.h>
#include <Preferences.h>
#include <SPIFFS.h>
#include <esp_heap_caps.h>
#include "cn_font.h"
#include "voice_data.h"
#include "USB.h"
#include "USBAudioCard.h"
#include "USBHIDKeyboard.h"
#include <WiFi.h>
#include "Audio.h"
#include <WebServer.h>
#include <DNSServer.h>
#include "soc/rtc_cntl_reg.h"
#include "esp32-hal-tinyusb.h"
#include "pxfont.h"
#include "cnpx.h"

// v4.2：串口也走 TinyUSB 复合设备（CDC + UAC 麦克风 + HID 键盘）
// 因此编译需 USBMode=default + CDCOnBoot=disabled（否则核心会提前启动 TinyUSB）
USBCDC cdcSerial(0);
#undef Serial
#define Serial cdcSerial

/* ───────────── 常量 ───────────── */
static const int SCR_W = 240;
static const int SCR_H = 135;
static const int PW = 135;
static const int PH = 240;
static const int DIE_SIZE = 54;
static const int DIE_Y = 67;

enum Mode : uint8_t { M_ROLL = 0, M_DUEL, M_CARD, M_BOARD, M_COUNT };
static const char* MODE_NAME[M_COUNT] = { "摇骰喝酒", "比大小", "大冒险", "记分板" };

// 应用（主菜单）: 骰子 / 工具 / 飞机 / 语音输入
enum App : uint8_t { APP_MENU = 0, APP_DICE, APP_RADIO, APP_TOOLS, APP_COUNT };
static const char* APP_ENTRY[4] = { "骰子喝酒", "工具包", "飞机大战", "语音输入" };

// 工具包子工具
enum Tool : uint8_t { T_SW = 0, T_LEVEL, T_METRO, T_COUNT };
static const char* TOOL_NAME[T_COUNT] = { "秒表", "水平仪", "节拍器" };

// 设置上下文：骰子设置 / 飞机设置
enum SettingsKind : uint8_t { SK_DICE = 0 };

enum Drink : uint8_t { D_WINE = 0, D_BEER, D_SHOT };
static const char* DRINK_NAME[3] = { "红酒", "啤酒", "白酒" };
static const uint16_t DRINK_COLOR[3] = { 0xFF10, 0xFE60, 0xCEFF };

#define C_BG      0x0000
#define C_TEXT    0xFFFF
#define C_DIM     0x9CF3
#define C_GOLD    0xFE60
#define C_GREEN   0x07E0
#define C_CYAN    0x07FF
#define C_RED     0xF800
#define C_FACE    0xFFDE
#define C_DIEB    0x8C71
#define C_ICON    0xBDF7
#define C_TRUTH   0x5D9F
#define C_DARE    0xFD20
#define C_PANEL   0x1082
#define C_SEL     0x18E3

static const int H_N = 16;              // 历史轮数
static const int CARD_MAX = 32;         // 每类最多卡数
static const int CARD_BYTES = 72;       // 单卡最大字节数（UTF-8）

static const uint16_t PLAYER_COLORS[8] = {
  0x07FF, 0xFE60, 0x07E0, 0xF800, 0xFD20, 0xB81F, 0x4D7F, 0xF81F
};

// 语音片段顺序（必须与 tools/gen_voice.py 的 CLIPS 一致）
enum VoiceId : uint8_t {
  V_N1, V_N2, V_N3, V_N4, V_N5, V_N6, V_N7, V_N8,
  V_C1, V_C2, V_C3, V_C4, V_C5, V_C6,
  V_WINE, V_BEER, V_SHOT, V_DRINK,
  V_LUCKY, V_LEOPARD, V_TIE, V_TURN, V_WIN, V_SKIP, V_TRUTH, V_DARE,
  V_COUNT
};

/* ───────────── 内置默认题库（首次开机写入 SPIFFS） ───────────── */
static const char* CARDS_TRUTH[] = {
  "你最近一次喝醉是什么时候？",
  "在场谁最可能第一个喝倒？",
  "说出你手机里最舍不得删的照片",
  "你做过最疯狂的一件事是什么？",
  "你的初恋发生在几岁？",
  "上一次哭是因为什么事情？",
  "你最想和在场谁交换人生？",
  "说出一件从没告诉过别人的事",
  "你暗恋过在场的人吗？老实说",
  "你最后悔的一次决定是什么？",
  "说出你微信置顶的第一个人是谁",
  "你觉得自己最大的缺点是什么？",
  "你手机里有没有不能给对象看的照片？",
  "你撒过最大的谎是什么？",
  "在场的人里你最想跟谁做朋友？",
  "你偷偷喜欢过朋友的另一半吗？",
  "你做过最丢脸的事是什么？",
  "如果能删掉一段记忆，你会删哪段？",
  "你觉得在场谁最假？小声告诉我",
  "你最近一次心动是什么时候？",
};
static const char* CARDS_DARE[] = {
  "学三声猫叫，直到大家满意",
  "对左边的人表白十秒钟",
  "用屁股写出自己的名字",
  "原地转五圈，再走一条直线",
  "模仿在场一个人的说话方式",
  "给通讯录第五个人发一条在吗",
  "大声唱出你最爱的一句歌词",
  "和右边的人碰杯并大喊干杯",
  "做一个最丑的表情保持十秒",
  "夸右边的人三句话，不能重复",
  "单脚站立三十秒，倒了喝一口",
  "用方言说一句我最帅",
  "对着镜头比一个爱心，保持五秒",
  "用播音腔念一段菜单",
  "和左边的人对视十秒不许笑",
  "表演一个你最擅长的才艺",
  "说出在场每个人的一个优点",
  "学一种动物走路绕场一圈",
  "给微信第一个联系人发一句夸夸",
  "用方言唱一句生日快乐歌",
};
static const uint8_t N_DEF_TRUTH = sizeof(CARDS_TRUTH) / sizeof(CARDS_TRUTH[0]);
static const uint8_t N_DEF_DARE = sizeof(CARDS_DARE) / sizeof(CARDS_DARE[0]);

/* ───────────── 状态 ───────────── */
Preferences prefs;
bool fsOk = false;

SettingsKind settingsKind = SK_DICE;
App app = APP_DICE;         // 默认进骰子应用
uint8_t menuSel = 0;
App settingsReturn = APP_DICE;
Tool tool = T_SW;

// 秒表
uint32_t swAccum = 0;
uint32_t swStart = 0;
bool swRunning = false;
uint32_t swLap = 0;        // 上一圈用时
uint32_t swLapBase = 0;    // 上一圈起点(累计)

// 水平仪
float lvBaseX = 0, lvBaseY = 0;   // 校准零点 (g)

// 节拍器
uint16_t bpm = 120;
uint32_t lastBeatMs = 0;
uint32_t lastTapMs = 0;
uint8_t beatIdx = 0;

bool aLongUsed = false;

Mode mode = M_ROLL;
bool rolling = false;
bool settingsOpen = false;
uint8_t settingsItem = 0;               // 0人数 1音量 2音效

uint8_t playerCount = 4;
uint16_t sips[8] = { 0 };
uint8_t curPlayer = 0;
uint8_t boardPage = 0;

uint8_t volumePct = 40;                 // 0-100，步进 20，默认 40
bool soundOn = true;
bool voiceOn = true;
static bool usbMicOn = false;

// 语音播报（片段拼接）
static uint8_t* vbuf = nullptr;
static size_t vbufCap = 0;
static bool vbufPsram = false;
static uint8_t voiceSeq[6];
static uint8_t voiceSeqN = 0;

bool hasRoll = false;
uint8_t die1 = 0, die2 = 0;
bool hasCard = false;
bool cardIsTruth = false;
uint8_t cardIdx = 0;
uint16_t lastCardKey = 0xFFFF;

// 题库（运行时副本）
static char truthBuf[CARD_MAX][CARD_BYTES];
static char dareBuf[CARD_MAX][CARD_BYTES];
uint8_t nTruth = 0, nDare = 0;

// 历史（环形）
uint8_t histSips[H_N];
uint8_t histWho[H_N];
uint8_t histCount = 0, histHead = 0;

Drink drinkKind = D_BEER;
uint8_t drinkCnt = 1;
uint16_t verdictColor = C_TEXT;
char verdict[48] = "";

int battery = -1;
uint32_t inputLockUntil = 0;

// 简易时钟（主机同步 / 编译时间兜底）
static uint8_t clockH = 0, clockM = 0;
static uint32_t clockBaseMs = 0;
static int32_t clockBaseMin = 0;
static bool clockSyncedByHost = false;

static bool clockRtcOk = false;

static bool clockSetRtc(int y, int mo, int d, int hh, int mm, int ss) {
  if (!M5.Rtc.isEnabled()) return false;
  m5::rtc_datetime_t dt;
  memset(&dt, 0, sizeof(dt));
  dt.date.year = (int16_t)y;
  dt.date.month = (int8_t)mo;
  dt.date.date = (int8_t)d;
  dt.date.weekDay = -1;
  dt.time.hours = (int8_t)hh;
  dt.time.minutes = (int8_t)mm;
  dt.time.seconds = (int8_t)ss;
  return M5.Rtc.setDateTime(dt);
}

// 开机取时间顺序：RTC → NVS 上次同步 → 编译时间
static void clockInit() {
  clockRtcOk = false;
  M5.Rtc.begin(&M5.In_I2C, M5.getBoard());
  if (M5.Rtc.isEnabled()) {
    m5::rtc_datetime_t dt;
    if (M5.Rtc.getDateTime(&dt) && dt.date.year >= 2024
        && dt.time.hours >= 0 && dt.time.hours < 24) {
      clockRtcOk = true;
      clockBaseMin = dt.time.hours * 60 + dt.time.minutes;
      clockBaseMs = millis();
      return;
    }
  }
  uint16_t saved = prefs.getUShort("clk", 0xFFFF);
  if (saved != 0xFFFF && saved < 24 * 60) {
    clockBaseMin = saved;
    clockBaseMs = millis();
    return;
  }
  const char* bt = __TIME__;
  clockBaseMin = ((bt[0] - '0') * 10 + (bt[1] - '0')) * 60
               + ((bt[3] - '0') * 10 + (bt[4] - '0'));
  clockBaseMs = millis();
}

static void clockGet(uint8_t& h, uint8_t& m) {
  int32_t mins = clockBaseMin + (int32_t)((millis() - clockBaseMs) / 60000UL);
  mins %= (24 * 60);
  if (mins < 0) mins += 24 * 60;
  h = (uint8_t)(mins / 60);
  m = (uint8_t)(mins % 60);
}
uint8_t pendingSfx = 0;
bool bLongUsed = false;

// 跳过手势 A+B
bool aPending = false;
uint32_t aPendingAt = 0;
bool comboUsed = false;

// 摇晃检测
float imuLast[3] = { 0, 0, 0 };
bool imuValid = false;
float shakeAcc = 0;
uint32_t lastShakeMs = 0;
static const float SHAKE_TRIGGER = 5.0f;   // 累计强度阈值
static const float SHAKE_CLAMP   = 1.5f;   // 单帧限幅（防阻塞后过期采样突刺）
static const uint32_t SHAKE_LOCKOUT = 1000; // ms 冷却（从掷骰结束算起）

/* ═════════════ 存 / 取 ═════════════ */
static void applyVolume() {
  M5.Speaker.setVolume((uint16_t)volumePct * 255 / 100);
}

static void saveState() {
  prefs.putUChar("players", playerCount);
  prefs.putUChar("cur", curPlayer);
  prefs.putUChar("vol", volumePct);
  prefs.putUChar("snd", soundOn ? 1 : 0);
  prefs.putUChar("vc", voiceOn ? 1 : 0);
  prefs.putUShort("bpm", bpm);
  prefs.putUShort("lvx", (uint16_t)(int16_t)(lvBaseX * 1000));
  prefs.putUShort("lvy", (uint16_t)(int16_t)(lvBaseY * 1000));
  prefs.putBytes("sips", sips, sizeof(sips));
  prefs.putBytes("hsip", histSips, sizeof(histSips));
  prefs.putBytes("hwho", histWho, sizeof(histWho));
  prefs.putUChar("hn", histCount);
  prefs.putUChar("hh", histHead);
}

static void loadState() {
  playerCount = prefs.getUChar("players", 4);
  if (playerCount < 2) playerCount = 2;
  if (playerCount > 8) playerCount = 8;
  prefs.getBytes("sips", sips, sizeof(sips));
  curPlayer = prefs.getUChar("cur", 0);
  if (curPlayer >= playerCount) curPlayer = 0;
  volumePct = prefs.getUChar("vol", 40);
  if (volumePct > 100) volumePct = 40;
  soundOn = prefs.getUChar("snd", 1) != 0;
  voiceOn = prefs.getUChar("vc", 1) != 0;
  bpm = prefs.getUShort("bpm", 120);
  if (bpm < 40 || bpm > 240) bpm = 120;
  lvBaseX = (int16_t)prefs.getUShort("lvx", 0) / 1000.0f;
  lvBaseY = (int16_t)prefs.getUShort("lvy", 0) / 1000.0f;
  prefs.getBytes("hsip", histSips, sizeof(histSips));
  prefs.getBytes("hwho", histWho, sizeof(histWho));
  histCount = prefs.getUChar("hn", 0);
  if (histCount > H_N) histCount = 0;
  histHead = prefs.getUChar("hh", 0) % H_N;
}

static void advancePlayer() {
  curPlayer = (curPlayer + 1) % playerCount;
  saveState();
}

static void histPush(uint8_t s, uint8_t who) {
  histSips[histHead] = s > 15 ? 15 : s;
  histWho[histHead] = who;
  histHead = (histHead + 1) % H_N;
  if (histCount < H_N) histCount++;
}

/* ═════════════ 汉字绘制（比例字距） ═════════════ */
static lgfx::v1::LovyanGFX* drawGfx = nullptr;   // setup() 里绑定，避免全局构造期 M5.Lcd 未就绪
static int cnGlyphIndex(uint32_t cp) {
  for (int i = 0; i < CN_COUNT; ++i)
    if (CN_CODES[i] == cp) return i;
  return -1;
}

static int utf8Decode(const uint8_t* p, uint32_t* cp) {
  if (p[0] < 0x80) { *cp = p[0]; return 1; }
  if ((p[0] & 0xE0) == 0xC0) { *cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F); return 2; }
  if ((p[0] & 0xF0) == 0xE0) {
    *cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    return 3;
  }
  *cp = 0;
  return 4;
}

static int glyphW(int idx, bool big) {
  if (idx < 0) return big ? 12 : 8;
  int w = big ? CNW24[idx] : CNW16[idx];
  if (w == 0) return big ? 12 : 8;   // 24px 缺字（用户文本只在 16px 显示）
  return w;
}

static int cnTextWidth(const char* s, bool big) {
  const uint8_t* p = (const uint8_t*)s;
  int w = 0;
  while (*p) {
    uint32_t cp;
    int n = utf8Decode(p, &cp);
    w += glyphW(cnGlyphIndex(cp), big);
    p += n;
  }
  return w;
}

static int drawGlyph(int x, int y, uint32_t cp, uint16_t color, bool big) {
  int idx = cnGlyphIndex(cp);
  int w = glyphW(idx, big);
  if (idx >= 0 && cp != ' ') {
    const int h = big ? 24 : 16;
    const int bpr = big ? 3 : 2;
    const uint8_t* base = big ? CN24_BITS : CN16_BITS;
    const uint8_t* g = base + (size_t)idx * h * bpr;
    for (int row = 0; row < h; ++row) {
      for (int col = 0; col < w && col < h; ++col) {
        if (g[row * bpr + (col >> 3)] & (0x80 >> (col & 7)))
          drawGfx->writePixel(x + col, y + row, color);
      }
    }
  }
  return w;
}

static void cnDraw(int x, int y, const char* s, uint16_t color, bool big) {
  const uint8_t* p = (const uint8_t*)s;
  int cx = x;
  drawGfx->startWrite();
  while (*p) {
    uint32_t cp;
    int n = utf8Decode(p, &cp);
    cx += drawGlyph(cx, y, cp, color, big);
    p += n;
  }
  drawGfx->endWrite();
}

static void cnDrawCenter(int y, const char* s, uint16_t color, bool big) {
  int w = cnTextWidth(s, big);
  cnDraw((SCR_W - w) / 2, y, s, color, big);
}

static void cnDrawCenterAt(int cx, int y, const char* s, uint16_t color, bool big) {
  int w = cnTextWidth(s, big);
  cnDraw(cx - w / 2, y, s, color, big);
}

static void cnDrawRight(int right, int y, const char* s, uint16_t color, bool big) {
  int w = cnTextWidth(s, big);
  cnDraw(right - w, y, s, color, big);
}

// 浮雕文字（深色阴影 + 亮字）
static void cnDrawEmb(int x, int y, const char* s, uint16_t fg, uint16_t shadow, bool big) {
  cnDraw(x, y + 1, s, shadow, big);
  cnDraw(x, y, s, fg, big);
}

static void cnDrawRightEmb(int right, int y, const char* s, uint16_t fg, uint16_t shadow, bool big) {
  int w = cnTextWidth(s, big);
  cnDrawEmb(right - w, y, s, fg, shadow, big);
}

static void cnDrawCenterEmbAt(int cx, int y, const char* s, uint16_t fg, uint16_t shadow, bool big) {
  int w = cnTextWidth(s, big);
  cnDrawEmb(cx - w / 2, y, s, fg, shadow, big);
}

static void cnDrawWrapped(const char* s, int x, int y, int maxW, int lineH, uint16_t color, bool big) {
  const uint8_t* p = (const uint8_t*)s;
  int cx = x, cy = y, lineW = 0, line = 0;
  drawGfx->startWrite();
  while (*p) {
    uint32_t cp;
    int n = utf8Decode(p, &cp);
    int cw = glyphW(cnGlyphIndex(cp), big);
    if (lineW + cw > maxW && lineW > 0) {
      if (++line > 1) break;
      cx = x;
      cy += lineH;
      lineW = 0;
    }
    drawGlyph(cx, cy, cp, color, big);
    cx += cw;
    lineW += cw;
    p += n;
  }
  drawGfx->endWrite();
}

/* ═════════════ 像素字体（5x7） ═════════════ */
static const uint8_t PIXFONT[6][7] = {
  { 0b01111, 0b00001, 0b00001, 0b00001, 0b10001, 0b10001, 0b01110 },  // J
  { 0b01110, 0b10001, 0b10001, 0b11111, 0b10001, 0b10001, 0b10001 },  // A
  { 0b11110, 0b10001, 0b10001, 0b11110, 0b10100, 0b10010, 0b10001 },  // R
  { 0b10001, 0b10001, 0b10001, 0b10001, 0b10001, 0b01010, 0b00100 },  // V
  { 0b11111, 0b00100, 0b00100, 0b00100, 0b00100, 0b00100, 0b11111 },  // I
  { 0b01111, 0b10000, 0b10000, 0b01110, 0b00001, 0b00001, 0b11110 },  // S
};

static int pixCharIndex(char c) {
  switch (c) {
    case 'J': return 0;
    case 'A': return 1;
    case 'R': return 2;
    case 'V': return 3;
    case 'I': return 4;
    case 'S': return 5;
  }
  return -1;
}

static int pixelTextWidth(const char* s, int scale) {
  int n = strlen(s);
  return n ? n * 6 * scale - scale : 0;
}

static void drawPixelText(const char* s, int x, int y, int scale, uint16_t color) {
  int cx = x;
  for (const char* p = s; *p; ++p) {
    int idx = pixCharIndex(*p);
    if (idx < 0) { cx += 4 * scale; continue; }
    for (int row = 0; row < 7; ++row) {
      uint8_t bits = PIXFONT[idx][row];
      for (int col = 0; col < 5; ++col) {
        if (bits & (1 << (4 - col)))
          M5.Lcd.fillRect(cx + col * scale, y + row * scale, scale, scale, color);
      }
    }
    cx += 6 * scale;
  }
}

/* ═════════════ 音效 ═════════════ */
static void sfxClick() { if (soundOn) M5.Speaker.tone(1400, 25); }

static void sfxResult() {
  if (!soundOn) return;
  M5.Speaker.tone(988, 80); delay(95);
  M5.Speaker.tone(1319, 140);
}

static void sfxLucky() {
  if (!soundOn) return;
  M5.Speaker.tone(1047, 70); delay(85);
  M5.Speaker.tone(1319, 70); delay(85);
  M5.Speaker.tone(1568, 160);
}

static void sfxBig() {
  if (!soundOn) return;
  const int ns[] = { 523, 659, 784, 1047, 1319 };
  for (int i = 0; i < 5; ++i) { M5.Speaker.tone(ns[i], 70); delay(120); }
}

static void sfxDuel() {
  if (!soundOn) return;
  M5.Speaker.tone(660, 80); delay(95);
  M5.Speaker.tone(880, 80); delay(95);
  M5.Speaker.tone(1320, 150);
}

static void sfxCard() {
  if (!soundOn) return;
  M5.Speaker.tone(520, 45); delay(60);
  M5.Speaker.tone(780, 85);
}

static void sfxSkip() {
  if (!soundOn) return;
  M5.Speaker.tone(620, 40); delay(60);
  M5.Speaker.tone(440, 70);
}

static void playPendingSfx() {
  switch (pendingSfx) {
    case 1: sfxResult();  break;
    case 2: sfxDuel();    break;
    case 3: sfxResult();  break;
    case 4: sfxBig();     break;
    case 5: sfxLucky();   break;
    case 7: sfxCard();    break;
    case 8: sfxDuel();    break;
    default: sfxResult(); break;
  }
  pendingSfx = 0;
}

/* ═════════════ 语音播报 ═════════════ */
static uint8_t vidPlayer(uint8_t p) { return V_N1 + (p % 8); }

static uint8_t vidCount(uint8_t c) {
  if (c < 1) c = 1;
  if (c > 6) c = 6;
  return V_C1 + (c - 1);
}

// 按序拼接语音片段到 PSRAM 缓冲，一次性异步播放
static void saySeq(const uint8_t* ids, uint8_t n) {
  if (!voiceOn || n == 0) return;
  size_t total = 0;
  for (uint8_t i = 0; i < n; ++i) total += VOICE_LEN[ids[i]];
  if (total == 0) return;
  if (total + 64 > vbufCap) {
    uint8_t* nb = (uint8_t*)heap_caps_malloc(total + 4096,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    vbufPsram = (nb != nullptr);
    if (!nb) nb = (uint8_t*)malloc(total + 4096);
    if (!nb) return;
    if (vbuf) free(vbuf);
    vbuf = nb;
    vbufCap = total + 4096;
  }
  M5.Speaker.stop();   // 确保旧缓冲不再被读取
  size_t off = 0;
  for (uint8_t i = 0; i < n; ++i) {
    memcpy(vbuf + off, VOICE_BLOB + VOICE_OFF[ids[i]], VOICE_LEN[ids[i]]);
    off += VOICE_LEN[ids[i]];
  }
  bool ok = M5.Speaker.playRaw((const int16_t*)vbuf, off / 2, VOICE_RATE, false, 1, -1, true);
  Serial.printf("[dice] say clips=%d bytes=%d psram=%d ok=%d\n",
                n, (int)off, vbufPsram ? 1 : 0, ok ? 1 : 0);
}

static void sayPending() {
  if (voiceSeqN) {
    saySeq(voiceSeq, voiceSeqN);
    voiceSeqN = 0;
  }
}

/* ═════════════ 骰子 / 图标 ═════════════ */
static void drawDie(int cx, int cy, int size, uint8_t v, uint16_t border) {
  int r = size / 2;
  M5.Lcd.fillRoundRect(cx - r + 2, cy - r + 3, size, size, 12, 0x10A2);
  M5.Lcd.fillRoundRect(cx - r, cy - r, size, size, 12, C_FACE);
  M5.Lcd.drawRoundRect(cx - r, cy - r, size, size, 12, border);

  if (v == 0) {
    cnDraw(cx - 6, cy - 12, "?", 0x2124, true);
    return;
  }

  static const uint16_t PIPS[7] = { 0, 0x010, 0x101, 0x111, 0x145, 0x155, 0x16D };
  uint16_t pipCol = (v == 1 || v == 4) ? 0xE000 : 0x0000;
  int o = size * 27 / 100;
  int pr = size / 12 + 1;
  for (int i = 0; i < 9; ++i) {
    if (!(PIPS[v] & (1 << i))) continue;
    int gx = (i % 3) - 1;
    int gy = (i / 3) - 1;
    M5.Lcd.fillCircle(cx + gx * o, cy + gy * o, pr, pipCol);
  }
}

static void drawIcon(int x, int y, Drink d) {
  if (d == D_WINE) {
    M5.Lcd.fillTriangle(x + 4, y + 2, x + 20, y + 2, x + 12, y + 13, 0xE000);
    M5.Lcd.fillRect(x + 11, y + 13, 2, 6, C_ICON);
    M5.Lcd.fillRect(x + 7, y + 19, 10, 2, C_ICON);
  } else if (d == D_BEER) {
    M5.Lcd.fillRoundRect(x + 3, y + 6, 13, 15, 2, 0xFE60);
    M5.Lcd.fillCircle(x + 7, y + 5, 3, 0xFFFF);
    M5.Lcd.fillCircle(x + 12, y + 4, 3, 0xFFFF);
    M5.Lcd.fillCircle(x + 5, y + 4, 2, 0xFFFF);
    M5.Lcd.drawRoundRect(x + 16, y + 9, 6, 8, 3, 0xFE60);
    M5.Lcd.drawRoundRect(x + 17, y + 10, 4, 6, 2, 0xFE60);
  } else {
    M5.Lcd.fillRect(x + 6, y + 7, 12, 13, 0x39E7);
    M5.Lcd.fillRect(x + 7, y + 13, 10, 6, 0xFFFF);
    M5.Lcd.drawRect(x + 6, y + 7, 12, 13, C_ICON);
  }
}

/* ═════════════ 界面 ═════════════ */
static void drawBattery() {
  int x = 214, y = 4;
  M5.Lcd.drawRect(x, y, 18, 10, C_DIM);
  M5.Lcd.fillRect(x + 18, y + 3, 2, 4, C_DIM);
  if (battery >= 0) {
    int w = battery * 14 / 100;
    if (w < 1) w = 1;
    uint16_t c = (battery <= 20) ? C_RED : (battery <= 50 ? C_GOLD : C_GREEN);
    M5.Lcd.fillRect(x + 2, y + 2, w, 6, c);
    char b[8];
    snprintf(b, sizeof(b), "%d%%", battery);
    cnDrawRight(x - 4, 1, b, C_DIM, false);
  }
}

static void drawTopBarTitle(const char* title, int dots, int active) {
  M5.Lcd.fillGradientRect(0, 0, SCR_W, 18, 0x2945, 0x0000,
                          lgfx::v1::fill_style_t::vertical_linear);
  cnDraw(6, 1, title, C_TEXT, false);
  if (dots > 0) {
    int x0 = 104 - (dots - 1) * 5;
    for (int i = 0; i < dots; ++i) {
      int dx = x0 + i * 11;
      if (i == active) M5.Lcd.fillCircle(dx, 9, 3, C_CYAN);
      else M5.Lcd.fillCircle(dx, 9, 2, 0x4208);
    }
  }
  drawBattery();
}

static void drawTopBar() { drawTopBarTitle(MODE_NAME[mode], M_COUNT, mode); }

static void drawTopBarApp() {
  switch (app) {
    case APP_MENU:  drawTopBarTitle("应用", 0, 0); break;
    case APP_DICE:  drawTopBar(); break;
    case APP_TOOLS: drawTopBarTitle(TOOL_NAME[tool], T_COUNT, tool); break;
    default: break;   // 飞机大战自绘 HUD
  }
}

static uint8_t pageCount() { return (playerCount + 3) / 4 + 1; }  // 排行页 + 图表页

static void drawTurnLine() {
  M5.Lcd.fillRect(0, 18, SCR_W, 16, C_BG);
  char buf[48];
  if (mode == M_BOARD) {
    cnDrawCenter(18, "A翻页 长按清零", C_DIM, false);
    return;
  }
  if (mode == M_CARD) {
    if (hasCard) {
      snprintf(buf, sizeof(buf), "玩家%d 完成它", curPlayer + 1);
      cnDrawCenter(18, buf, C_DIM, false);
    } else {
      snprintf(buf, sizeof(buf), "轮到 玩家%d", curPlayer + 1);
      cnDrawCenter(18, buf, C_CYAN, false);
    }
    return;
  }
  if (mode == M_DUEL) {
    char a[16], b[16];
    snprintf(a, sizeof(a), "玩家%d", curPlayer + 1);
    snprintf(b, sizeof(b), "玩家%d", (curPlayer + 1) % playerCount + 1);
    const char* mid = " 对 ";
    int wa = cnTextWidth(a, false);
    int wm = cnTextWidth(mid, false);
    int wb = cnTextWidth(b, false);
    int x = (SCR_W - wa - wm - wb) / 2;
    cnDraw(x, 18, a, C_CYAN, false);          // 左骰玩家
    cnDraw(x + wa, 18, mid, C_DIM, false);
    cnDraw(x + wa + wm, 18, b, C_RED, false); // 右骰玩家
    return;
  }
  if (hasRoll) {
    snprintf(buf, sizeof(buf), "玩家%d 累计%d口", curPlayer + 1, sips[curPlayer]);
    cnDrawCenter(18, buf, C_DIM, false);
  } else {
    snprintf(buf, sizeof(buf), "轮到 玩家%d", curPlayer + 1);
    cnDrawCenter(18, buf, C_CYAN, false);
  }
}

static void drawDiceZone() {
  M5.Lcd.fillRect(0, 34, SCR_W, 66, C_BG);
  uint8_t v1 = hasRoll ? die1 : 0;
  uint8_t v2 = hasRoll ? die2 : 0;
  uint16_t b1 = C_DIEB, b2 = C_DIEB;
  if (mode == M_DUEL) {   // 左=当前玩家(青) 右=下一位(红)
    b1 = C_CYAN;
    b2 = C_RED;
  }
  drawDie(76, DIE_Y, DIE_SIZE, v1, b1);
  drawDie(164, DIE_Y, DIE_SIZE, v2, b2);
}

static const char* cardText(bool truth, uint8_t idx) {
  if (truth) return (idx < nTruth) ? truthBuf[idx] : "";
  return (idx < nDare) ? dareBuf[idx] : "";
}

static void drawCardPanel() {
  M5.Lcd.fillRect(0, 34, SCR_W, 66, C_BG);
  uint16_t accent = hasCard ? (cardIsTruth ? C_TRUTH : C_DARE) : 0x39E7;
  M5.Lcd.fillRoundRect(10, 37, 220, 60, 8, C_PANEL);
  M5.Lcd.drawRoundRect(10, 37, 220, 60, 8, accent);
  if (!hasCard) {
    cnDrawCenterAt(120, 42, "摇一摇抽卡", C_DIM, false);
    cnDrawCenterAt(120, 64, "?", C_GOLD, true);
    return;
  }
  cnDrawWrapped(cardText(cardIsTruth, cardIdx), 22, 48, 200, 24, C_TEXT, false);
}

static void drawBottom() {
  M5.Lcd.fillRect(0, 100, SCR_W, SCR_H - 100, C_BG);

  if (mode == M_CARD) {
    if (!hasCard) {
      cnDrawCenter(102, "摇一摇 或 按A", C_DIM, false);
      cnDrawCenter(118, "A+B 跳过当前玩家", 0x632C, false);
      return;
    }
    cnDraw(10, 104, cardIsTruth ? "真心话" : "大冒险",
           cardIsTruth ? C_TRUTH : C_DARE, true);
    cnDrawRight(234, 110, "按A换一张", C_DIM, false);
    return;
  }

  if (!hasRoll) {
    cnDrawCenter(102, "摇一摇 或 按A", C_DIM, false);
    cnDrawCenter(118, "A+B 跳过当前玩家", 0x632C, false);
    return;
  }
  int w = cnTextWidth(verdict, true);
  if (w > 196) {
    cnDrawCenter(110, verdict, verdictColor, false);
  } else {
    drawIcon(8, 106, drinkKind);
    cnDraw(42 + (192 - w) / 2, 105, verdict, verdictColor, true);
  }
}

static void drawBoard() {
  M5.Lcd.fillRect(0, 34, SCR_W, 101, C_BG);

  uint8_t pages = pageCount();
  if (boardPage >= pages) boardPage = 0;
  if (boardPage == pages - 1) {   // 图表页
    cnDraw(10, 36, "近16轮 走势", C_DIM, false);
    int base = 120;
    M5.Lcd.drawFastHLine(10, base, 220, 0x39E7);
    if (histCount == 0) {
      cnDrawCenter(80, "还没有记录", 0x632C, false);
      return;
    }
    int start = (histHead - histCount + H_N) % H_N;
    for (int i = 0; i < histCount; ++i) {
      int idx = (start + i) % H_N;
      int v = histSips[idx];
      if (v > 10) v = 10;
      int h = v * 6;
      if (h < 3) h = 3;
      int x = 12 + i * 13;
      uint16_t col;
      if (histWho[idx] == 0xFF) col = C_GOLD;
      else if (histWho[idx] == 0xFE) col = C_DIM;
      else col = PLAYER_COLORS[histWho[idx] & 7];
      M5.Lcd.fillRoundRect(x, base - h, 10, h, 2, col);
    }
    return;
  }

  uint8_t ord[8];
  for (int i = 0; i < playerCount; ++i) ord[i] = i;
  for (int i = 1; i < playerCount; ++i) {
    uint8_t key = ord[i];
    int j = i - 1;
    while (j >= 0 && sips[ord[j]] < sips[key]) {
      ord[j + 1] = ord[j];
      --j;
    }
    ord[j + 1] = key;
  }
  uint8_t start = boardPage * 4;

  for (int row = 0; row < 4; ++row) {
    int idx = start + row;
    if (idx >= playerCount) break;
    int p = ord[idx];
    int y = 36 + row * 24;
    uint16_t tc = (p == curPlayer) ? C_CYAN : C_TEXT;
    if (p == curPlayer) M5.Lcd.fillRoundRect(4, y - 1, 232, 22, 5, C_SEL);
    char b[16];
    snprintf(b, sizeof(b), "%d", idx + 1);
    cnDraw(10, y + 3, b, (idx == 0) ? C_GOLD : C_DIM, false);
    snprintf(b, sizeof(b), "玩家%d", p + 1);
    cnDraw(30, y + 3, b, tc, false);
    snprintf(b, sizeof(b), "%d口", sips[p]);
    cnDrawRight(230, y + 3, b, tc, false);
  }
}

static void drawAll() {
  M5.Lcd.setRotation(1);
  M5.Lcd.fillScreen(C_BG);
  drawTopBar();
  drawTurnLine();
  if (mode == M_BOARD) { drawBoard(); return; }
  if (mode == M_CARD) drawCardPanel();
  else drawDiceZone();
  drawBottom();
}

static void drawSettings() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x0A0C10);
  M5.Lcd.fillRect(0, 0, PW, 34, 0x101318);
  M5.Lcd.drawFastHLine(0, 33, PW, 0x1E232C);
  cnDraw(10, 5, "设置", C_TEXT, true);
  cnDrawRight(124, 8, "骰子", 0x6A7280, false);

  const char* labels[4] = { "玩家人数", "音量", "音效", "播报" };
  char vals[4][12];
  snprintf(vals[0], sizeof(vals[0]), "%d人", playerCount);
  snprintf(vals[1], sizeof(vals[1]), "%d%%", volumePct);
  snprintf(vals[2], sizeof(vals[2]), "%s", soundOn ? "开" : "关");
  snprintf(vals[3], sizeof(vals[3]), "%s", voiceOn ? "开" : "关");
  for (int i = 0; i < 4; ++i) {
    int y = 42 + i * 44;
    bool sel = (i == settingsItem);
    if (sel) {
      M5.Lcd.fillRect(0, y, PW, 40, 0x1E2430);
      M5.Lcd.fillRect(0, y, 3, 40, 0x4FD1FF);
    } else {
      M5.Lcd.fillRect(0, y, PW, 40, 0x0C0E13);
    }
    M5.Lcd.drawFastHLine(0, y + 42, PW, 0x161A21);
    cnDraw(14, y + 12, labels[i], sel ? 0xEAF2FF : C_TEXT, false);
    cnDrawRight(120, y + 12, vals[i], sel ? 0x4FD1FF : C_DIM, false);
  }
  cnDrawCenterAt(PW / 2, 222, "A调 B换 长按返回", 0x6A7280, false);
}

// 设置项调整（按上下文）
static void settingsAdjust() {
  if (settingsItem == 0) {
    playerCount = (playerCount >= 8) ? 2 : playerCount + 1;
    if (curPlayer >= playerCount) curPlayer = 0;
  } else if (settingsItem == 1) {
    volumePct = (volumePct >= 100) ? 0 : volumePct + 20;
    applyVolume();
  } else if (settingsItem == 2) {
    soundOn = !soundOn;
  } else {
    voiceOn = !voiceOn;
    if (!voiceOn) M5.Speaker.stop();
  }
  saveState();
  sfxClick();
  drawSettings();
  Serial.printf("[dice] set sk=%d item=%d players=%d vol=%d snd=%d vc=%d\n",
                (int)settingsKind, settingsItem, playerCount, volumePct,
                soundOn ? 1 : 0, voiceOn ? 1 : 0);
}

static void drawTestPage() {
  M5.Lcd.setRotation(1);
  M5.Lcd.fillScreen(C_BG);
  cnDraw(6, 4, "玩家3 累计12口 A1B2 100%", C_TEXT, false);
  cnDraw(6, 24, "喝2口啤酒", C_TEXT, true);
  cnDraw(6, 52, "6-6 豹王！全场干杯", C_GOLD, true);
  drawDie(40, 102, 44, 5, C_DIEB);
  drawDie(98, 102, 44, 3, C_DIEB);
  drawIcon(136, 92, D_BEER);
  cnDrawRight(232, 100, "自检 OK", C_GREEN, false);
  M5.Lcd.drawRect(0, 0, SCR_W, SCR_H, C_GOLD);
}

/* ═════════════ 主菜单（简约） ═════════════ */
static void pxText(int x, int y, const char* s, uint16_t color, uint8_t scale) {
  for (; *s; ++s) {
    char ch = *s;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 32 || ch > 90) ch = ' ';
    const uint8_t* g = PX5x7[(uint8_t)ch - 32];
    for (int col = 0; col < 5; ++col)
      for (int row = 0; row < 7; ++row)
        if (g[col] & (1 << row))
          drawGfx->fillRect(x + col * scale, y + row * scale, scale, scale, color);
    x += 6 * scale;
  }
}

static int pxWidth(const char* s, uint8_t scale) {
  int n = strlen(s);
  return n > 0 ? n * 6 * scale - scale : 0;
}

static void pxCenter(int y, const char* s, uint16_t color, uint8_t scale) {
  pxText((PW - pxWidth(s, scale)) / 2, y, s, color, scale);
}

static void drawBatteryPortrait() {
  // 电量百分比（点阵，小字）
  if (battery >= 0) {
    char b[8];
    snprintf(b, sizeof(b), "%d%%", battery);
    int w = pxWidth(b, 1);
    pxText(104 - w, 7, b, battery <= 20 ? 0xFF7070 : 0xC8D2E0, 1);
  }

  // 电池外壳
  M5.Lcd.drawRoundRect(107, 5, 19, 10, 3, 0x8A96A8);
  M5.Lcd.fillRect(126, 8, 2, 4, 0x8A96A8);
  M5.Lcd.fillRect(109, 7, 15, 6, 0x101820);

  if (battery >= 0) {
    int w = battery * 15 / 100;
    if (w < 1) w = 1;
    if (w > 15) w = 15;
    uint16_t c = (battery <= 20) ? 0xFF5A5A : (battery <= 50 ? 0xFDCB60 : 0x39E75F);
    M5.Lcd.fillRect(109, 7, w, 6, c);
  }
}

// 菜单位置 → 应用
static void radioEnter(bool autoPlay);

struct MenuApp {
  const char* name;
  uint8_t icon;
  void (*enter)();
};

static void enterDiceApp()  { app = APP_DICE;  drawAll(); }
static void enterRadioApp() { radioEnter(true); }
static void enterToolsApp() { app = APP_TOOLS; toolEnter(); }

static const MenuApp MENU_APPS[] = {
  { "骰子喝酒", 0, enterDiceApp },
  { "收音机",   1, enterRadioApp },
  { "工具包",   2, enterToolsApp },
};
static const uint8_t MENU_N = sizeof(MENU_APPS) / sizeof(MENU_APPS[0]);

static uint8_t menuIndexOf(App a) {
  if (a == APP_RADIO) return 1;
  if (a == APP_TOOLS) return 2;
  return 0;
}

static void drawMenuIconBig(int i, int x, int y, uint16_t c) {
  if (i == 0) {              // 骰子
    M5.Lcd.drawRoundRect(x, y, 28, 28, 7, c);
    M5.Lcd.drawRoundRect(x + 1, y + 1, 26, 26, 6, c);
    const int px[5] = { 6, 22, 14, 22, 6 };
    const int py[5] = { 6, 22, 14, 6, 22 };
    for (int k = 0; k < 5; ++k) M5.Lcd.fillCircle(x + px[k], y + py[k], 2, c);
  } else if (i == 1) {       // 麦克风
    M5.Lcd.drawRoundRect(x + 9, y, 10, 16, 4, c);
    M5.Lcd.drawRoundRect(x + 10, y + 1, 8, 14, 3, c);
    M5.Lcd.drawCircle(x + 14, y + 16, 11, c);
    M5.Lcd.fillRect(x + 4, y + 16, 20, 12, 0);
    M5.Lcd.drawFastVLine(x + 14, y + 25, 4, c);
    M5.Lcd.drawFastHLine(x + 9, y + 29, 10, c);
  } else if (i == 2) {       // 收音机（声波）
    M5.Lcd.fillCircle(x + 6, y + 14, 3, c);
    M5.Lcd.drawCircle(x + 6, y + 14, 9, c);
    M5.Lcd.drawCircle(x + 6, y + 14, 13, c);
  } else {                   // 工具（滑杆）
    M5.Lcd.drawFastHLine(x, y + 8, 28, c);
    M5.Lcd.drawFastHLine(x, y + 9, 28, c);
    M5.Lcd.fillCircle(x + 8, y + 8, 3, c);
    M5.Lcd.drawFastHLine(x, y + 21, 28, c);
    M5.Lcd.drawFastHLine(x, y + 22, 28, c);
    M5.Lcd.fillCircle(x + 20, y + 21, 3, c);
  }
}

static void drawMenu() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x0000);

  M5.Lcd.fillGradientRect(0, 0, PW, 22, 0x2945, 0x0000,
                          lgfx::v1::fill_style_t::vertical_linear);
  M5.Lcd.drawFastHLine(0, 21, PW, 0xFD20);
  {
    uint8_t hh, mm;
    clockGet(hh, mm);
    char tb[8];
    snprintf(tb, sizeof(tb), "%02u:%02u", hh, mm);
    pxText(8, 7, tb, 0xFFFFFF, 1);
  }
  drawBatteryPortrait();

  if (MENU_N <= 3) {
    for (int i = 0; i < MENU_N; ++i) {
      int x = 4, y = 30 + i * 62, w = 127, h = 56;
      bool sel = (i == menuSel);
      if (sel) {
        M5.Lcd.drawRoundRect(x, y, w, h, 12, 0xFD20);
        M5.Lcd.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 11, 0xFD20);
        M5.Lcd.fillRoundRect(x + 5, y + 5, w - 10, 4, 2, 0xFD20);
      } else {
        M5.Lcd.drawRoundRect(x, y, w, h, 12, 0x18212D);
      }
      drawMenuIconBig(MENU_APPS[i].icon, x + 14, y + 14, sel ? 0xFD20 : 0x8A96A8);
      cnDraw(x + 56, y + 20, MENU_APPS[i].name, sel ? 0xFFFFFF : 0xC2CCDA, false);
    }
  } else {
    uint8_t page = menuSel / 4;
    for (int k = 0; k < 4; ++k) {
      uint8_t idx = page * 4 + k;
      int x = 4 + (k % 2) * 66;
      int y = 30 + (k / 2) * 88;
      int w = 61, h = 84;
      if (idx >= MENU_N) continue;
      bool sel = (idx == menuSel);
      if (sel) {
        M5.Lcd.drawRoundRect(x, y, w, h, 12, 0xFD20);
        M5.Lcd.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 11, 0xFD20);
        M5.Lcd.fillRoundRect(x + 5, y + 5, w - 10, 4, 2, 0xFD20);
      } else {
        M5.Lcd.drawRoundRect(x, y, w, h, 12, 0x18212D);
      }
      drawMenuIconBig(MENU_APPS[idx].icon, x + 16, y + 12, sel ? 0xFD20 : 0x8A96A8);
      int tw = cnTextWidth(MENU_APPS[idx].name, false);
      cnDraw(x + (w - tw) / 2, y + 50, MENU_APPS[idx].name, sel ? 0xFFFFFF : 0xC2CCDA, false);
    }
    uint8_t pages = (MENU_N + 3) / 4;
    int total = pages * 10 - 4;
    int x0 = (PW - total) / 2;
    for (int p = 0; p < pages; ++p)
      M5.Lcd.fillCircle(x0 + p * 10 + 2, 202, 2, (p == page) ? 0xFD20 : 0x2A3442);
  }

  M5.Lcd.drawFastHLine(0, 214, PW, 0x10161F);
  cnDraw(8, 218, "A 进入", 0xC8D2E0, false);
  cnDrawRight(126, 218, "B 换项", 0x6A7484, false);
}

/* ═════════════ 工具包 ═════════════ */
static uint32_t swElapsed() {
  return swAccum + (swRunning ? millis() - swStart : 0);
}

static void drawStopwatch() {
  M5.Lcd.fillRect(0, 18, SCR_W, SCR_H - 18, C_BG);
  uint32_t ms = swElapsed();
  unsigned mins = (ms / 60000) % 100;
  unsigned secs = (ms / 1000) % 60;
  unsigned tenth = (ms / 100) % 10;
  char buf[20];
  snprintf(buf, sizeof(buf), "%02u:%02u.%u", mins, secs, tenth);
  M5.Lcd.setFont(&fonts::FreeSansBold24pt7b);
  M5.Lcd.setTextColor(C_TEXT, C_BG);
  int w = M5.Lcd.textWidth(buf);
  M5.Lcd.setCursor((SCR_W - w) / 2, 30);
  M5.Lcd.print(buf);

  if (swLap) {
    uint32_t l = swLap;
    snprintf(buf, sizeof(buf), "圈 %02u:%02u.%u",
             (unsigned)((l / 60000) % 100), (unsigned)((l / 1000) % 60), (unsigned)((l / 100) % 10));
  } else {
    snprintf(buf, sizeof(buf), "圈 --:--.-");
  }
  cnDrawCenter(76, buf, C_GOLD, false);

  M5.Lcd.fillCircle(120, 100, 4, swRunning ? C_GREEN : 0x632C);
  cnDrawCenter(114, swRunning ? "A暂停 长按A计次" : "A开始 长按A清零", C_DIM, false);
}

static void drawLevel() {
  M5.Lcd.fillRect(0, 18, SCR_W, SCR_H - 18, C_BG);
  float ax = 0, ay = 0, az = 0;
  bool ok = M5.Imu.getAccel(&ax, &ay, &az);
  float dx = ax - lvBaseX;
  float dy = ay - lvBaseY;
  int cx = 120, cy = 74, R = 32;
  bool level = ok && (fabsf(dx) < 0.04f && fabsf(dy) < 0.04f);
  cnDrawCenter(20, level ? "水平" : "倾斜", level ? C_GREEN : C_DIM, false);
  cnDrawRight(230, 20, "长按A校准", 0x632C, false);
  M5.Lcd.drawCircle(cx, cy, R, 0x39E7);
  M5.Lcd.drawCircle(cx, cy, R * 2 / 3, 0x2945);
  M5.Lcd.drawFastHLine(cx - R, cy, R * 2, 0x2945);
  M5.Lcd.drawFastVLine(cx, cy - R, R * 2, 0x2945);
  if (ok) {
    float px = cx + dx * 70.0f;
    float py = cy + dy * 70.0f;
    float d = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy));
    if (d > R - 8) {
      px = cx + (px - cx) * (R - 8) / d;
      py = cy + (py - cy) * (R - 8) / d;
    }
    M5.Lcd.fillCircle((int)px, (int)py, 7, level ? C_GREEN : C_GOLD);
    float gx = asinf(fmaxf(-1.0f, fminf(1.0f, dx))) * 57.2958f;
    float gy = asinf(fmaxf(-1.0f, fminf(1.0f, dy))) * 57.2958f;
    char b[32];
    snprintf(b, sizeof(b), "X %.1f  Y %.1f 度", gx, gy);
    cnDrawCenter(114, b, C_DIM, false);
  }
}

static void drawMetronome() {
  M5.Lcd.fillRect(0, 18, SCR_W, SCR_H - 18, C_BG);
  char buf[8];
  snprintf(buf, sizeof(buf), "%d", bpm);
  cnDrawCenter(32, buf, C_GOLD, true);
  cnDrawCenter(62, "BPM", C_DIM, false);
  for (int i = 0; i < 4; ++i) {
    int x = 96 + i * 16;
    if (i == beatIdx) M5.Lcd.fillCircle(x, 88, 5, (i == 0) ? C_GOLD : C_CYAN);
    else M5.Lcd.drawCircle(x, 88, 5, 0x4208);
  }
  cnDrawCenter(108, "点按A测速 长按A重置", C_DIM, false);
}

static void tapTempo() {
  uint32_t now = millis();
  if (lastTapMs && now - lastTapMs > 2500) lastTapMs = 0;
  if (lastTapMs) {
    uint32_t iv = now - lastTapMs;
    if (iv > 120) {
      int v = 60000 / (int)iv;
      if (v < 40) v = 40;
      if (v > 240) v = 240;
      bpm = v;
      saveState();
      drawMetronome();
      if (soundOn) M5.Speaker.tone(1500, 20);
    }
  }
  lastTapMs = now;
}

static void metronomeTick() {
  uint32_t interval = 60000UL / bpm;
  if (millis() - lastBeatMs >= interval) {
    lastBeatMs = millis();
    bool accent = (beatIdx == 0);
    if (soundOn) M5.Speaker.tone(accent ? 1568 : 1047, accent ? 45 : 22);
    drawMetronome();               // 高亮当前拍
    beatIdx = (beatIdx + 1) % 4;
  }
}

static void drawTools() {
  M5.Lcd.setRotation(1);
  M5.Lcd.fillScreen(C_BG);
  drawTopBarTitle(TOOL_NAME[tool], T_COUNT, tool);
  if (tool == T_SW) drawStopwatch();
  else if (tool == T_LEVEL) drawLevel();
  else drawMetronome();
}

static void toolEnter() {
  if (tool == T_METRO) {
    lastBeatMs = millis();
    beatIdx = 0;
  }
  drawTools();
}

/* ═════════════ 网络收音机 ═════════════ */

#define ST_MAX 12

struct Station { char name[24]; char url[128]; };

static Station stations[ST_MAX];
static uint8_t stationCount = 0;
static uint8_t stationIdx = 0;
static Audio* radio = nullptr;
static bool radioAudioOn = false;
static bool radioWifiStarted = false;
static uint32_t radioWifiAt = 0;
static uint32_t radioDrawAt = 0;
static uint8_t radioState = 0;   // 0 未配置 1 连WiFi 2 连接中 3 播放 4 暂停 5 失败
static char radioErr[40] = "";
static char radioTitle[80] = "";
#define WIFI_MAX 5
struct WifiCred { char ssid[33]; char pass[65]; };
static WifiCred wifiList[WIFI_MAX];
static uint8_t wifiCount = 0;

static void wifiSaveAll() {
  prefs.putUChar("wn", wifiCount);
  for (int i = 0; i < wifiCount; ++i) {
    char k[8];
    snprintf(k, sizeof(k), "s%d", i);
    prefs.putString(k, wifiList[i].ssid);
    snprintf(k, sizeof(k), "p%d", i);
    prefs.putString(k, wifiList[i].pass);
  }
}

static void wifiLoad() {
  wifiCount = prefs.getUChar("wn", 0);
  if (wifiCount > WIFI_MAX) wifiCount = WIFI_MAX;
  for (int i = 0; i < wifiCount; ++i) {
    char k[8];
    snprintf(k, sizeof(k), "s%d", i);
    String s = prefs.getString(k, "");
    snprintf(k, sizeof(k), "p%d", i);
    String p = prefs.getString(k, "");
    strncpy(wifiList[i].ssid, s.c_str(), sizeof(wifiList[i].ssid) - 1);
    wifiList[i].ssid[sizeof(wifiList[i].ssid) - 1] = 0;
    strncpy(wifiList[i].pass, p.c_str(), sizeof(wifiList[i].pass) - 1);
    wifiList[i].pass[sizeof(wifiList[i].pass) - 1] = 0;
  }
  // 迁移旧的单条配置
  if (wifiCount == 0) {
    String s = prefs.getString("ssid", "");
    String p = prefs.getString("wp", "");
    if (s.length()) {
      strncpy(wifiList[0].ssid, s.c_str(), sizeof(wifiList[0].ssid) - 1);
      strncpy(wifiList[0].pass, p.c_str(), sizeof(wifiList[0].pass) - 1);
      wifiCount = 1;
      wifiSaveAll();
    }
  }
}

// 新增/更新：最新的放最前，超过 5 个淘汰最旧的
static void wifiAdd(const char* ssid, const char* pass) {
  if (!ssid || !ssid[0]) return;
  if (!pass) pass = "";
  int found = -1;
  for (int i = 0; i < wifiCount; ++i)
    if (strcmp(wifiList[i].ssid, ssid) == 0) { found = i; break; }
  if (found > 0) {
    WifiCred t = wifiList[found];
    for (int j = found; j > 0; --j) wifiList[j] = wifiList[j - 1];
    wifiList[0] = t;
  } else if (found < 0) {
    int top = (wifiCount < WIFI_MAX) ? wifiCount : WIFI_MAX - 1;
    for (int j = top; j > 0; --j) wifiList[j] = wifiList[j - 1];
    memset(&wifiList[0], 0, sizeof(WifiCred));
    strncpy(wifiList[0].ssid, ssid, sizeof(wifiList[0].ssid) - 1);
    if (wifiCount < WIFI_MAX) ++wifiCount;
  }
  strncpy(wifiList[0].pass, pass, sizeof(wifiList[0].pass) - 1);
  wifiList[0].pass[sizeof(wifiList[0].pass) - 1] = 0;
  wifiSaveAll();
}

// 扫描并连接已知网络中信号最好的
static void wifiBeginBest() {
  int best = -1;
  int bestRssi = -1000;
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; ++i) {
    String s = WiFi.SSID(i);
    for (int j = 0; j < wifiCount; ++j) {
      if (s == wifiList[j].ssid && WiFi.RSSI(i) > bestRssi) {
        bestRssi = WiFi.RSSI(i);
        best = j;
      }
    }
  }
  WiFi.scanDelete();
  if (best < 0) best = 0;
  WiFi.begin(wifiList[best].ssid, wifiList[best].pass);
  Serial.printf("[dice] wifi try %s rssi=%d\n", wifiList[best].ssid, bestRssi);
}
static bool receivingStations = false;
static File stationFile;

static WebServer* portalServer = nullptr;
static DNSServer* portalDns = nullptr;
static bool portalActive = false;
static M5Canvas* radioCanvas = nullptr;
static bool radioCanvasReady = false;
static char apName[24] = "M5StickS3-Setup";
static volatile uint8_t radioVuLevel = 0;
static uint8_t radioVuDisp = 0;
static uint8_t radioVuPeak = 0;
static uint32_t volShowUntil = 0;

static const char PORTAL_HTML[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>M5 收音机配网</title>
<style>body{background:#0b0f14;color:#e8edf5;font-family:-apple-system,sans-serif;margin:0;padding:24px}
h2{font-size:20px;margin:0 0 6px}p{color:#7a8698;font-size:13px;margin:0 0 18px}
label{display:block;margin:16px 0 6px;color:#9aa6b8;font-size:14px}
input{width:100%;box-sizing:border-box;padding:12px;border-radius:8px;border:1px solid #2a3648;background:#121a26;color:#fff;font-size:16px}
button{margin-top:22px;width:100%;padding:14px;border:0;border-radius:10px;background:#ff7a18;color:#111;font-size:17px;font-weight:600}
small{color:#556070}</style></head><body>
<h2>M5 收音机配网</h2><p>输入 2.4GHz WiFi 的账号和密码（不支持 5GHz）</p>
<form method="post" action="/save">
<label>WiFi 名称 (SSID)</label><input name="ssid" maxlength="32" required>
<label>密码</label><input name="pass" type="password" maxlength="63">
<button>保存并重启</button></form>
<p style="margin-top:16px"><small>保存后设备会自动重启，进「收音机」即可播放</small></p>
</body></html>)HTML";

static void writeDefaultStations() {
  File f = SPIFFS.open("/stations.txt", FILE_WRITE);
  if (!f) return;
  f.println("Groove Salad|http://ice1.somafm.com/groovesalad-128-mp3");
  f.println("Drone Zone|http://ice1.somafm.com/dronezone-128-mp3");
  f.println("Lush|http://ice1.somafm.com/lush-128-mp3");
  f.println("Deep Space One|http://ice1.somafm.com/deepspaceone-128-mp3");
  f.println("Indie Pop Rocks|http://ice1.somafm.com/indiepop-128-mp3");
  f.close();
}

static void loadStations() {
  stationCount = 0;
  if (!SPIFFS.exists("/stations.txt")) writeDefaultStations();
  File f = SPIFFS.open("/stations.txt", FILE_READ);
  if (!f) return;
  while (f.available() && stationCount < ST_MAX) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() < 8 || line[0] == '#') continue;
    int p = line.indexOf('|');
    if (p <= 0) continue;
    String n = line.substring(0, p);
    String u = line.substring(p + 1);
    n.trim();
    u.trim();
    if (!u.startsWith("http")) continue;
    strncpy(stations[stationCount].name, n.c_str(), sizeof(stations[0].name) - 1);
    stations[stationCount].name[sizeof(stations[0].name) - 1] = 0;
    strncpy(stations[stationCount].url, u.c_str(), sizeof(stations[0].url) - 1);
    stations[stationCount].url[sizeof(stations[0].url) - 1] = 0;
    stationCount++;
  }
  f.close();
  if (stationIdx >= stationCount) stationIdx = 0;
}

static void radioInfo(Audio::msg_t m) {
  if (m.e == Audio::evt_streamtitle && m.s) {
    strncpy(radioTitle, m.s, sizeof(radioTitle) - 1);
    radioTitle[sizeof(radioTitle) - 1] = 0;
    return;
  }
  if (m.e == Audio::evt_vu && m.vec1.size() >= 2) {
    uint8_t l = (uint8_t)m.vec1[0];
    uint8_t r = (uint8_t)m.vec1[1];
    radioVuLevel = (l > r) ? l : r;
    return;
  }
}

static const char* radioStateText() {
  switch (radioState) {
    case 0: return "未配置 WiFi";
    case 1: return "连接 WiFi…";
    case 2: return "缓冲中…";
    case 3: return "播放中";
    case 4: return "已暂停";
    default: return "连接失败";
  }
}

static void radioDrawPortalTo(lgfx::v1::LovyanGFX* g) {
  g->setRotation(0);
  g->fillScreen(0x000000);
  g->fillGradientRect(0, 0, PW, 22, 0x2945, 0x0000,
                          lgfx::v1::fill_style_t::vertical_linear);
  g->drawFastHLine(0, 21, PW, 0xFD20);
  cnDraw(8, 3, "配网模式", 0xFFFFFF, false);

  cnDrawCenterAt(PW / 2, 38, "手机连接热点", 0x9AA3B2, false);
  cnDrawCenterAt(PW / 2, 62, apName, 0xFD20, false);
  cnDrawCenterAt(PW / 2, 96, "浏览器打开", 0x9AA3B2, false);
  pxCenter(118, "192.168.4.1", 0x8FD7FF, 2);
  cnDrawCenterAt(PW / 2, 156, "输入 WiFi 账号密码", 0xEAF2FF, false);
  cnDrawCenterAt(PW / 2, 176, "保存后自动重启", 0x7A8698, false);
  cnDrawCenterAt(PW / 2, 210, "长按B 取消", 0x556070, false);
}

static void drawPortal() {
  lgfx::v1::LovyanGFX* g = &M5.Lcd;
  if (radioCanvasReady) { g = (lgfx::v1::LovyanGFX*)radioCanvas; drawGfx = g; }
  radioDrawPortalTo(g);
  if (radioCanvasReady) { radioCanvas->pushSprite(0, 0); drawGfx = &M5.Lcd; }
}

static void drawRadio() {
  lgfx::v1::LovyanGFX* g = &M5.Lcd;
  if (radioCanvasReady) { g = (lgfx::v1::LovyanGFX*)radioCanvas; drawGfx = g; }
  radioDrawTo(g);
  if (radioCanvasReady) { radioCanvas->pushSprite(0, 0); drawGfx = &M5.Lcd; }
}

static void radioPortalStart() {
  if (portalActive) return;
  uint64_t chip = ESP.getEfuseMac();
  snprintf(apName, sizeof(apName), "M5Stick3-%04X", (unsigned)(chip & 0xFFFF));

  WiFi.mode(WIFI_AP);
  WiFi.softAP(apName);

  portalDns = new DNSServer();
  if (portalDns) portalDns->start(53, "*", WiFi.softAPIP());

  portalServer = new WebServer(80);
  if (portalServer) {
    portalServer->on("/", []() {
      portalServer->send_P(200, "text/html", PORTAL_HTML);
    });
    portalServer->on("/save", HTTP_POST, []() {
      String ssid = portalServer->arg("ssid");
      String pass = portalServer->arg("pass");
      if (ssid.length() == 0) {
        portalServer->send(400, "text/plain", "SSID empty");
        return;
      }
      wifiAdd(ssid.c_str(), pass.c_str());
      portalServer->send_P(200, "text/html",
                           "<meta charset='utf-8'><body style='background:#0b0f14;color:#e8edf5;"
                           "font-family:-apple-system;padding:32px'><h2>已保存，重启中…</h2></body>");
      delay(900);
      ESP.restart();
    });
    portalServer->onNotFound([]() {
      portalServer->send_P(200, "text/html", PORTAL_HTML);
    });
    portalServer->begin();
  }
  portalActive = true;
  drawPortal();
  Serial.printf("[dice] portal ap=%s\n", apName);
}

static void radioPortalStop() {
  if (!portalActive) return;
  if (portalServer) {
    portalServer->stop();
    delete portalServer;
    portalServer = nullptr;
  }
  if (portalDns) {
    portalDns->stop();
    delete portalDns;
    portalDns = nullptr;
  }
  WiFi.softAPdisconnect(true);
  portalActive = false;
}

static void radioPortalTick() {
  if (!portalActive) return;
  if (portalDns) portalDns->processNextRequest();
  if (portalServer) portalServer->handleClient();
}

static void radioDrawTo(lgfx::v1::LovyanGFX* g) {
  g->setRotation(0);
  g->fillScreen(0x000000);
  g->fillGradientRect(0, 0, PW, 22, 0x2945, 0x0000,
                      lgfx::v1::fill_style_t::vertical_linear);
  g->drawFastHLine(0, 21, PW, 0xFD20);
  cnDraw(8, 3, "收音机", 0xFFFFFF, false);

  // WiFi 信号
  int rssi = WiFi.RSSI();
  int bars = (WiFi.status() != WL_CONNECTED) ? 0
           : (rssi > -55 ? 4 : (rssi > -65 ? 3 : (rssi > -75 ? 2 : 1)));
  for (int i = 0; i < 4; ++i) {
    int h = 4 + i * 3;
    uint16_t c = (i < bars) ? 0x39E75F : 0x1F2A36;
    g->fillRect(88 + i * 5, 18 - h, 3, h, c);
  }

  // 电池
  g->drawRoundRect(110, 5, 17, 10, 3, 0x8A96A8);
  g->fillRect(127, 8, 2, 4, 0x8A96A8);
  g->fillRect(112, 7, 13, 6, 0x101820);
  if (battery >= 0) {
    int w = battery * 13 / 100;
    if (w < 1) w = 1;
    uint16_t c = (battery <= 20) ? 0xFF5A5A : (battery <= 50 ? 0xFDCB60 : 0x39E75F);
    g->fillRect(112, 7, w, 6, c);
  }

  if (radioState == 0) {
    cnDrawCenterAt(PW / 2, 56, "未配置 WiFi", 0xFD8040, false);
    cnDrawCenterAt(PW / 2, 92, "按 A 开始配网", 0xEAF2FF, false);
    cnDrawCenterAt(PW / 2, 124, "手机连热点", 0x9AA3B2, false);
    cnDrawCenterAt(PW / 2, 144, apName, 0xFD20, false);
    cnDrawCenterAt(PW / 2, 172, "浏览器打开 192.168.4.1", 0x7A8698, false);
    cnDrawCenterAt(PW / 2, 208, "长按B 返回", 0x556070, false);
    return;
  }
  if (stationCount == 0) {
    cnDrawCenterAt(PW / 2, 90, "没有电台", 0xFD8040, false);
    cnDrawCenterAt(PW / 2, 116, "上传 stations.txt", 0x9AA3B2, false);
    return;
  }

  const Station& st = stations[stationIdx];

  // 台名（最多两行）
  cnDrawWrapped(st.name, 8, 32, 119, 17, 0xEAF2FF, false);

  // 状态
  uint16_t sc = (radioState == 3) ? 0x39E75F
              : (radioState == 5 || radioState == 0) ? 0xFD8040
              : 0xFDCB60;
  g->fillCircle(12, 92, 4, sc);
  cnDraw(24, 84, radioStateText(), sc, false);
  char idxb[16];
  snprintf(idxb, sizeof(idxb), "%u/%u", (unsigned)(stationIdx + 1), (unsigned)stationCount);
  cnDrawRight(126, 84, idxb, 0x556070, false);

  // 码率 / 编码 / 采样率
  if (radioState == 3 || radioState == 4) {
    char b[40];
    snprintf(b, sizeof(b), "%uK %s %.1fK",
             (unsigned)(radio ? radio->getBitRate() / 1000 : 0),
             radio ? radio->getCodecname() : "",
             radio ? radio->getSampleRate() / 1000.0f : 0.0f);
    pxText(8, 106, b, 0x7A8698, 1);
  } else if (radioState == 5 && radioErr[0]) {
    cnDraw(8, 106, radioErr, 0x7A8698, false);
  }

  // ICY 标题（超长跑马灯）
  if (radioTitle[0]) {
    int tw = cnTextWidth(radioTitle, false);
    int off = 0;
    if (tw > 119) off = (millis() / 60) % (tw + 24);
    cnDraw(8 - off, 122, radioTitle, 0x8FD7FF, false);
  }

  // VU 阶梯表
  int lit = (int)radioVuDisp * 15 / 255;
  int pk = (int)radioVuPeak * 15 / 255;
  for (int i = 0; i < 15; ++i) {
    uint16_t c = (i > 11) ? 0xEF2E46 : (i > 8 ? 0xFCB045 : 0x2CD67D);
    bool on = (radioState == 3 || radioState == 4) && i < lit;
    g->fillRect(9 + i * 8, 166, 5, 22, on ? c : 0x131A24);
    if (on && i == pk && pk > 0) g->fillRect(9 + i * 8, 162, 5, 2, c);
  }
  g->drawFastHLine(8, 189, 119, 0x1C273E);

  // 缓冲进度
  if (radioState == 2) {
    g->fillRect(8, 194, 119, 3, 0x1A2430);
    int x = (millis() / 5) % 107;
    g->fillRect(8 + x, 194, 12, 3, 0xFDCB60);
  }

  // 音量
  cnDraw(8, 200, "音量", 0x7A8698, false);
  g->fillRect(40, 206, 86, 6, 0x1A2430);
  int vw = 86 * volumePct / 100;
  if (vw > 0) g->fillRect(40, 206, vw, 6, 0xFD20);

  cnDraw(8, 218, "A 播放  B 换台", 0x9AA3B2, false);

  // 音量浮层
  if (millis() < volShowUntil) {
    g->fillRoundRect(28, 90, 80, 54, 10, 0x0E141C);
    g->drawRoundRect(28, 90, 80, 54, 10, 0xFD20);
    char vb[8];
    snprintf(vb, sizeof(vb), "%d%%", volumePct);
    pxCenter(100, vb, 0xFD20, 3);
    cnDrawCenterAt(PW / 2, 126, "音量", 0x9AA3B2, false);
  }
}

static void radioStartAudio() {
  if (radio) { radio->stopSong(); delete radio; radio = nullptr; }
  M5.Speaker.end();
  // Speaker.end() 会关掉 AW8737 功放（M5PM1 0x11 bit3），音频库不会自己开
  M5.In_I2C.bitOn(0x6E, 0x11, 0b00001000, 100000);
  radio = new Audio();
  if (!radio) { radioState = 5; snprintf(radioErr, sizeof(radioErr), "内存不足"); return; }
  radio->audio_info_callback = radioInfo;
  radio->setPinout(17, 15, 14, 18);   // BCLK, LRCK, DOUT=G14, MCLK=G18
  radio->setVolume((uint8_t)(volumePct * 21 / 100));
  radioAudioOn = true;
}

static void radioConnect() {
  if (!radio || stationCount == 0) return;
  radioState = 2;
  radioErr[0] = 0;
  radioTitle[0] = 0;
  drawRadio();
  bool ok = radio->connecttohost(stations[stationIdx].url);
  radioState = ok ? 3 : 5;
  if (!ok) snprintf(radioErr, sizeof(radioErr), "连不上电台");
  drawRadio();
}

static void radioEnter(bool autoPlay) {
  app = APP_RADIO;
  if (!radioCanvasReady) {
    if (!radioCanvas) radioCanvas = new M5Canvas(&M5.Lcd);
    if (radioCanvas) {
      radioCanvas->setColorDepth(16);
      radioCanvas->setPsram(true);
      if (radioCanvas->createSprite(PW, PH)) radioCanvasReady = true;
    }
  }
  loadStations();
  stationIdx = prefs.getUChar("rch", 0);
  if (stationIdx >= stationCount) stationIdx = 0;
  wifiLoad();
  Serial.printf("[dice] radio enter stations=%d wifi=%d n=%d\n", stationCount,
                WiFi.status() == WL_CONNECTED ? 1 : 0, wifiCount);

  if (wifiCount == 0) {
    radioState = 0;
    drawRadio();
    Serial.println("[dice] radio nowifi");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  if (WiFi.status() != WL_CONNECTED) {
    radioState = 1;
    radioWifiStarted = true;
    radioWifiAt = millis();
    drawRadio();
    wifiBeginBest();
  } else {
    radioState = 2;
    if (!radioAudioOn) radioStartAudio();
    if (autoPlay) radioConnect();
  }
  drawRadio();
}

static void radioExit() {
  radioPortalStop();
  if (radio) {
    radio->stopSong();
    delete radio;
    radio = nullptr;
  }
  radioAudioOn = false;
  radioState = 0;
  if (radioCanvasReady) { radioCanvas->deleteSprite(); radioCanvasReady = false; }
  M5.Speaker.begin();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

static void radioVolumeUp() {
  volumePct = (volumePct >= 100) ? 20 : volumePct + 20;
  if (volumePct < 20) volumePct = 20;
  applyVolume();
  if (radio) radio->setVolume((uint8_t)(volumePct * 21 / 100));
  saveState();
  volShowUntil = millis() + 1500;
  drawRadio();
  Serial.printf("[dice] radio vol=%d\n", volumePct);
}

static void radioToggle() {
  if (!radio || radioState == 5) { radioConnect(); return; }
  if (radioState == 3) {
    radio->pauseResume();
    radioState = 4;
  } else if (radioState == 4) {
    radio->pauseResume();
    radioState = 3;
  }
  drawRadio();
}

static void radioNext() {
  if (stationCount == 0) return;
  stationIdx = (stationIdx + 1) % stationCount;
  prefs.putUChar("rch", stationIdx);
  if (!radio) radioStartAudio();
  radioConnect();
}

static void radioTick() {
  if (app != APP_RADIO) return;
  if (portalActive) { radioPortalTick(); return; }

  if (radioState == 0) return;

  if (WiFi.status() != WL_CONNECTED) {
    if (radioState == 3 || radioState == 4) { radioState = 1; }
    if (millis() - radioWifiAt > 12000) {   // 连不上就重新扫描已知网络
      radioWifiAt = millis();
      wifiBeginBest();
    }
  } else if (radioState == 1) {
    radioState = 2;
    if (!radioAudioOn) radioStartAudio();
    radioConnect();
  }

  if (radio) radio->loop();

  // VU 平滑 + 峰值衰减
  if (radioState == 3) {
    int target = radioVuLevel;
    radioVuDisp = (uint8_t)(radioVuDisp + (target - radioVuDisp) / 3);
    if (radioVuDisp > radioVuPeak) radioVuPeak = radioVuDisp;
    else if (radioVuPeak > 3) radioVuPeak -= 3;
    else radioVuPeak = 0;
  } else if (radioState != 4) {
    radioVuDisp = 0;
    radioVuPeak = 0;
  }

  uint32_t interval = 1000;
  if (radioState == 3) interval = 100;
  if (radioState == 2 || millis() < volShowUntil) interval = 120;
  if (cnTextWidth(radioTitle, false) > 119) interval = 100;
  if (millis() - radioDrawAt > interval) {
    radioDrawAt = millis();
    drawRadio();
  }
}

static void drawApp() {
  if (settingsOpen) { drawSettings(); return; }
  switch (app) {
    case APP_MENU:  drawMenu(); break;
    case APP_DICE:  drawAll(); break;
    case APP_TOOLS: drawTools(); break;
    case APP_RADIO: drawRadio(); break;
  }
}

static void enterApp(uint8_t idx) {
  if (idx >= MENU_N) idx = 0;
  MENU_APPS[idx].enter();
  Serial.printf("[dice] app=%d\n", (int)app);
}

/* ═════════════ 题库 SPIFFS ═════════════ */
static void copyCstr(char* dst, const char* src) {
  size_t n = strlen(src);
  if (n > CARD_BYTES - 1) {
    n = CARD_BYTES - 1;
    while (n > 0 && ((uint8_t)src[n] & 0xC0) == 0x80) --n;  // 不切断 UTF-8
  }
  memcpy(dst, src, n);
  dst[n] = 0;
}

static void loadDefaultCards() {
  nTruth = N_DEF_TRUTH > CARD_MAX ? CARD_MAX : N_DEF_TRUTH;
  nDare = N_DEF_DARE > CARD_MAX ? CARD_MAX : N_DEF_DARE;
  for (int i = 0; i < nTruth; ++i) copyCstr(truthBuf[i], CARDS_TRUTH[i]);
  for (int i = 0; i < nDare; ++i) copyCstr(dareBuf[i], CARDS_DARE[i]);
}

static void writeCardsFile() {
  if (!fsOk) return;
  File f = SPIFFS.open("/cards.txt", FILE_WRITE);
  if (!f) return;
  for (int i = 0; i < nTruth; ++i) f.printf("T:%s\n", truthBuf[i]);
  for (int i = 0; i < nDare; ++i) f.printf("D:%s\n", dareBuf[i]);
  f.close();
}

static bool loadCards() {
  nTruth = nDare = 0;
  if (!fsOk) {
    loadDefaultCards();
    return false;
  }
  File f = SPIFFS.open("/cards.txt", FILE_READ);
  if (f) {
    while (f.available()) {
      String line = f.readStringUntil('\n');
      line.trim();
      if (!line.length() || line[0] == '#') continue;
      if (line.startsWith("T:") && nTruth < CARD_MAX)
        copyCstr(truthBuf[nTruth++], line.c_str() + 2);
      else if (line.startsWith("D:") && nDare < CARD_MAX)
        copyCstr(dareBuf[nDare++], line.c_str() + 2);
    }
    f.close();
  }
  if (nTruth == 0 && nDare == 0) {
    loadDefaultCards();
    writeCardsFile();
    return false;
  }
  return true;
}

// 串口导入: 收到 'C' 后逐行接收 "T:..." / "D:..."，END 结束
// 先收进内存再一次性写盘（避免接收期间写闪存阻塞导致串口丢字节）
static void receiveCards() {
  if (!fsOk) {
    Serial.println("[dice] cards fail fs");
    return;
  }
  M5.Lcd.fillScreen(C_BG);
  cnDrawCenter(48, "导入题库", C_GOLD, true);
  cnDrawCenter(90, "串口发送中", C_DIM, false);
  Serial.println("[dice] cards ready");

  static char lines[64][96];
  int nLines = 0;
  char buf[96];
  int len = 0;
  uint32_t last = millis();
  bool ended = false;
  while (!ended && millis() - last < 20000) {
    if (!Serial.available()) { delay(2); continue; }
    int c = Serial.read();
    if (c < 0) continue;
    last = millis();
    if (c == '\n') {
      buf[len] = 0;
      len = 0;
      String line(buf);
      line.trim();
      if (line == "END") { ended = true; break; }
      if (line.length() && line[0] != '#' && nLines < 64) {
        strncpy(lines[nLines], line.c_str(), 95);
        lines[nLines][95] = 0;
        ++nLines;
      }
    } else if (c != '\r' && len < 95) {
      buf[len++] = c;
    }
  }
  if (ended) {
    File f = SPIFFS.open("/cards.txt", FILE_WRITE);
    if (f) {
      for (int i = 0; i < nLines; ++i) f.println(lines[i]);
      f.close();
    }
  }
  loadCards();
  Serial.printf("[dice] cards saved T=%d D=%d lines=%d\n", nTruth, nDare, nLines);
  sfxResult();
  drawAll();
}

/* ═════════════ 撒花 ═════════════ */
static void confettiBurst() {
  static const uint16_t cols[] = { 0xFE60, 0x07FF, 0xF800, 0x07E0, 0xFFFF };
  for (int f = 0; f < 10; ++f) {
    for (int i = 0; i < 3; ++i) {
      int x = random(12, 228);
      int y = random(38, 96);
      M5.Lcd.fillRect(x, y, 4, 3, cols[random(5)]);
    }
    delay(40);
  }
}

/* ═════════════ 掷骰逻辑 ═════════════ */
static void rollAnimation() {
  static const uint8_t delays[10] = { 45, 50, 55, 65, 75, 90, 110, 140, 175, 220 };
  for (int i = 0; i < 10; ++i) {
    M5.Lcd.fillRect(0, 34, SCR_W, 66, C_BG);
    int j1 = (int)random(-3, 4);
    int j2 = (int)random(-3, 4);
    drawDie(76 + j1, DIE_Y + j2, DIE_SIZE, random(1, 7), C_DIEB);
    drawDie(164 + j2, DIE_Y - j1, DIE_SIZE, random(1, 7), C_DIEB);
    if (soundOn) M5.Speaker.tone(1000 + random(700), 18);
    if (i == 9 && soundOn) M5.Speaker.tone(160, 60);
    delay(delays[i]);
  }
}

static void resolveRoll() {
  bool pair = (die1 == die2);
  drinkCnt = 0;
  if (pair && die1 == 1) {
    drinkKind = D_WINE;
    verdictColor = C_GREEN;
    snprintf(verdict, sizeof(verdict), "幸运！免喝一轮");
    pendingSfx = 5;
  } else if (pair && die1 == 6) {
    drinkKind = D_SHOT;
    drinkCnt = 1;
    verdictColor = C_GOLD;
    snprintf(verdict, sizeof(verdict), "豹王！全场干杯");
    for (int i = 0; i < playerCount; ++i) sips[i] += 1;
    histPush(playerCount, 0xFF);
    saveState();
    pendingSfx = 4;
  } else if (pair) {
    drinkKind = D_BEER;
    drinkCnt = die1;
    verdictColor = DRINK_COLOR[drinkKind];
    snprintf(verdict, sizeof(verdict), "对子！喝%d口啤酒", drinkCnt);
    sips[curPlayer] += drinkCnt;
    histPush(drinkCnt, curPlayer);
    saveState();
    pendingSfx = 6;
  } else {
    int sum = die1 + die2;
    if (sum <= 5)       { drinkKind = D_WINE; drinkCnt = 1; }
    else if (sum <= 9)  { drinkKind = D_BEER; drinkCnt = 2; }
    else                { drinkKind = D_SHOT; drinkCnt = 1; }
    verdictColor = DRINK_COLOR[drinkKind];
    snprintf(verdict, sizeof(verdict), "喝%d口%s", drinkCnt, DRINK_NAME[drinkKind]);
    sips[curPlayer] += drinkCnt;
    histPush(drinkCnt, curPlayer);
    saveState();
    pendingSfx = 6;
  }

  // 语音播报序列
  uint8_t q[5], n = 0;
  if (pair && die1 == 1) {
    q[n++] = V_LUCKY;
  } else if (pair && die1 == 6) {
    q[n++] = V_LEOPARD;
  } else if (pair) {
    q[n++] = vidPlayer(curPlayer);
    q[n++] = V_DRINK;
    q[n++] = vidCount(die1);
    q[n++] = V_BEER;
  } else {
    q[n++] = vidPlayer(curPlayer);
    q[n++] = V_DRINK;
    q[n++] = vidCount(drinkCnt);
    q[n++] = (drinkKind == D_WINE) ? V_WINE : (drinkKind == D_BEER ? V_BEER : V_SHOT);
  }
  memcpy(voiceSeq, q, n);
  voiceSeqN = n;
}

static void resolveDuel() {
  uint8_t me = curPlayer;
  uint8_t them = (curPlayer + 1) % playerCount;
  drinkKind = D_BEER;
  if (die1 > die2) {
    sips[them] += 1;
    verdictColor = C_GREEN;
    snprintf(verdict, sizeof(verdict), "玩家%d 赢！玩家%d 喝1口", me + 1, them + 1);
    histPush(1, them);
    pendingSfx = 8;
  } else if (die1 < die2) {
    sips[me] += 1;
    verdictColor = C_RED;
    snprintf(verdict, sizeof(verdict), "玩家%d 赢！玩家%d 喝1口", them + 1, me + 1);
    histPush(1, me);
    pendingSfx = 8;
  } else {
    sips[me] += 1;
    sips[them] += 1;
    verdictColor = C_DIM;
    snprintf(verdict, sizeof(verdict), "平局！各喝1口");
    histPush(2, 0xFE);
    pendingSfx = 3;
  }
  saveState();

  // 语音播报序列
  uint8_t q[5], n = 0;
  if (die1 > die2) {
    q[n++] = vidPlayer(me);
    q[n++] = V_WIN;
    q[n++] = vidPlayer(them);
    q[n++] = V_DRINK;
    q[n++] = V_C1;
  } else if (die1 < die2) {
    q[n++] = vidPlayer(them);
    q[n++] = V_WIN;
    q[n++] = vidPlayer(me);
    q[n++] = V_DRINK;
    q[n++] = V_C1;
  } else {
    q[n++] = V_TIE;
  }
  memcpy(voiceSeq, q, n);
  voiceSeqN = n;
}

static void resolveCard() {
  int guard = 0;
  uint16_t key;
  do {
    cardIsTruth = (nTruth && nDare) ? (random(2) == 0) : (nTruth > 0);
    uint8_t n = cardIsTruth ? nTruth : nDare;
    if (n == 0) { hasCard = false; return; }
    cardIdx = random(n);
    key = (cardIsTruth ? 100 : 0) + cardIdx;
  } while (key == lastCardKey && ++guard < 8);
  lastCardKey = key;
  hasCard = true;
  pendingSfx = 7;

  voiceSeq[0] = vidPlayer(curPlayer);
  voiceSeq[1] = cardIsTruth ? V_TRUTH : V_DARE;
  voiceSeqN = 2;
}

static void doRoll() {
  if (rolling) return;
  rolling = true;
  aPending = false;
  M5.Speaker.stop();   // 打断上一句播报

  if (hasRoll || hasCard) advancePlayer();
  hasRoll = false;
  hasCard = false;

  if (mode == M_CARD) {
    M5.Lcd.fillRect(0, 100, SCR_W, SCR_H - 100, C_BG);
    cnDrawCenter(110, "抽卡中", C_DIM, false);
    delay(220);
    resolveCard();
    drawAll();
    if (hasCard) {
      Serial.printf("[dice] card p%d %s: %s\n", curPlayer + 1,
                    cardIsTruth ? "TRUTH" : "DARE", cardText(cardIsTruth, cardIdx));
      playPendingSfx();
    }
    rolling = false;
    resetShakeState();   // 重建 IMU 基准，防止动画后假突刺二次触发
    sayPending();
    return;
  }

  M5.Lcd.fillRect(0, 100, SCR_W, SCR_H - 100, C_BG);
  cnDrawCenter(110, "摇骰中", C_DIM, false);
  delay(60);
  rollAnimation();

  die1 = random(1, 7);
  die2 = random(1, 7);
  if (mode == M_DUEL) resolveDuel();
  else resolveRoll();
  Serial.printf("[dice] mode=%d p%d roll=%d,%d -> %s\n",
                (int)mode, curPlayer + 1, die1, die2, verdict);
  hasRoll = true;
  drawTurnLine();
  drawDiceZone();
  drawBottom();

  if (die1 == 6 && die2 == 6) {
    confettiBurst();
    drawDiceZone();
    for (int i = 0; i < 3; ++i) {
      M5.Lcd.drawRect(0, 0, SCR_W, SCR_H, C_GOLD);
      delay(70);
      M5.Lcd.drawRect(0, 0, SCR_W, SCR_H, C_BG);
      delay(50);
    }
    drawDiceZone();
  }
  playPendingSfx();
  sayPending();
  rolling = false;
  resetShakeState();   // 重建 IMU 基准，防止动画后假突刺二次触发
}

static void skipPlayer() {
  aPending = false;
  hasRoll = hasCard = false;
  curPlayer = (curPlayer + 1) % playerCount;
  saveState();
  sfxSkip();
  drawAll();
  voiceSeq[0] = V_SKIP;
  voiceSeq[1] = V_TURN;
  voiceSeq[2] = vidPlayer(curPlayer);
  voiceSeqN = 3;
  sayPending();
  Serial.printf("[dice] skip -> p%d\n", curPlayer + 1);
}

/* ═════════════ 摇晃检测 ═════════════ */
// 掷骰动画是阻塞的，期间 IMU 停止采样；恢复后第一帧与旧基准的差值会异常大，
// 必须重置基准，否则一次摇晃会连续触发两次（两个玩家都掷骰）。
static void resetShakeState() {
  imuValid = false;
  shakeAcc = 0;
  lastShakeMs = millis();
}

// 纯逻辑：喂入一帧加速度，返回是否触发。便于自测注入假数据/假时钟。
static bool shakeUpdate(float ax, float ay, float az, uint32_t now) {
  if (!imuValid) {   // 首帧仅作基准（掷骰后重建基准，防止过期采样突刺）
    imuLast[0] = ax; imuLast[1] = ay; imuLast[2] = az;
    imuValid = true;
    return false;
  }
  float d = fabsf(ax - imuLast[0]) + fabsf(ay - imuLast[1]) + fabsf(az - imuLast[2]);
  imuLast[0] = ax; imuLast[1] = ay; imuLast[2] = az;
  if (d > SHAKE_CLAMP) d = SHAKE_CLAMP;
  shakeAcc = shakeAcc * 0.85f + d;
  if (shakeAcc > SHAKE_TRIGGER && (uint32_t)(now - lastShakeMs) > SHAKE_LOCKOUT) {
    shakeAcc = 0;
    lastShakeMs = now;
    return true;
  }
  return false;
}

static bool shakeDetect() {
  float ax, ay, az;
  if (!M5.Imu.getAccel(&ax, &ay, &az)) return false;
  return shakeUpdate(ax, ay, az, millis());
}

// 摇晃逻辑自测（串口命令 j）: 验证"一次摇晃只触发一次"
static void shakeSelfTest() {
  uint32_t t = 5000;
  // ① 正常摇晃应触发
  imuValid = false; shakeAcc = 0; lastShakeMs = 0;
  shakeUpdate(0, 0, 1.0f, t);
  bool trig = false;
  for (int i = 0; i < 10; ++i) {
    t += 10;
    trig |= shakeUpdate(0, 0, (i & 1) ? 1.0f : 2.5f, t);
  }
  bool ok1 = trig;

  // 模拟掷骰动画结束 → 重建基准
  uint32_t end = t + 1;
  imuValid = false; shakeAcc = 0; lastShakeMs = end;

  // ② 恢复后首帧（姿态可能完全不同）只当基准，不得触发
  bool ok2 = !shakeUpdate(1.2f, -0.7f, 0.3f, end + 10);

  // ③ 冷却 1000ms 内持续晃动不得触发
  bool ok3 = true;
  for (int i = 0; i < 20; ++i)
    ok3 &= !shakeUpdate((i & 1) ? 1.4f : 0.2f, 0, 0.9f, end + 20 + i * 40);

  // ④ 冷却结束后，真实持续摇晃应能触发
  bool trig2 = false;
  uint32_t t2 = end + 1100;
  for (int i = 0; i < 8; ++i) {
    t2 += 15;
    trig2 |= shakeUpdate((i & 1) ? 1.4f : 0.2f, 0, 0.9f, t2);
  }
  bool ok4 = trig2;

  resetShakeState();
  bool pass = ok1 && ok2 && ok3 && ok4;
  Serial.printf("[dice] shaketest %s (1=%d 2=%d 3=%d 4=%d)\n",
                pass ? "PASS" : "FAIL", ok1, ok2, ok3, ok4);
  if (soundOn) M5.Speaker.tone(pass ? 1568 : 300, 150);
}

/* ═════════════ 流程 ═════════════ */
static void nextMode() {
  mode = (Mode)((mode + 1) % M_COUNT);
  hasRoll = hasCard = false;
  die1 = die2 = 0;
  boardPage = 0;
  aPending = false;
  sfxClick();
  drawAll();
  Serial.printf("[dice] mode -> %d\n", (int)mode);
}

static void clearStats() {
  for (int i = 0; i < 8; ++i) sips[i] = 0;
  curPlayer = 0;
  boardPage = 0;
  histCount = histHead = 0;
  saveState();
  sfxLucky();
  drawApp();
  Serial.println("[dice] stats cleared");
}

static void printState() {
  Serial.printf("[dice] state mode=%d players=%d cur=%d vol=%d snd=%d vc=%d page=%d "
                "hist=%d app=%d menu=%d tool=%d bpm=%d sw=%lu sk=%d sips=[",
                (int)mode, playerCount, curPlayer, volumePct, soundOn ? 1 : 0,
                voiceOn ? 1 : 0, boardPage, histCount, (int)app, menuSel,
                (int)tool, bpm, (unsigned long)swElapsed(), (int)settingsKind);
  for (int i = 0; i < playerCount; ++i)
    Serial.printf("%d%s", sips[i], i + 1 < playerCount ? "," : "");
  Serial.println("]");
}

static void handleSerial() {
  if (!Serial.available()) return;

  // 主机下行指令（行协议）：[time]/[host]/[ack]/[text]
  if (Serial.peek() == '[') {
    char line[200];
    int n = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 300 && n < (int)sizeof(line) - 1) {
      if (!Serial.available()) { delay(5); continue; }
      int ch = Serial.read();
      if (ch == '\n') break;
      if (ch != '\r') line[n++] = (char)ch;
    }
    line[n] = 0;
    if (receivingStations) {
      if (strcmp(line, "[end]") == 0) {
        stationFile.close();
        receivingStations = false;
        loadStations();
        Serial.printf("[dice] stations %d\n", stationCount);
      } else {
        stationFile.println(line);
      }
      return;
    }
    if (strncmp(line, "[stations]", 10) == 0) {
      stationFile = SPIFFS.open("/stations.txt", FILE_WRITE);
      receivingStations = true;
      Serial.println("[dice] stations begin");
      return;
    }
    if (strncmp(line, "[wifi]", 6) == 0) {
      const char* t = line + 6;
      while (*t == ' ') ++t;
      const char* bar = strchr(t, '|');
      if (!bar) { Serial.println("[dice] wifi err"); return; }
      char ssid[40] = "";
      char pass[64] = "";
      int sl = (int)(bar - t);
      if (sl > 39) sl = 39;
      memcpy(ssid, t, sl);
      ssid[sl] = 0;
      strncpy(pass, bar + 1, sizeof(pass) - 1);
      wifiAdd(ssid, pass);
      Serial.printf("[dice] wifi saved n=%d\n", wifiCount);
      return;
    }
    if (strncmp(line, "[time]", 6) == 0) {
      int Y = 0, Mo = 0, D = 0, hh = 0, mm = 0, ss = 0;
      bool ok = false;
      if (sscanf(line + 6, " %d-%d-%d %d:%d:%d", &Y, &Mo, &D, &hh, &mm, &ss) == 6
          && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
        clockBaseMin = hh * 60 + mm;
        clockBaseMs = millis();
        ok = clockSetRtc(Y, Mo, D, hh, mm, ss) || true;
      } else if (sscanf(line + 6, " %d:%d", &hh, &mm) == 2
                 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
        clockBaseMin = hh * 60 + mm;
        clockBaseMs = millis();
        m5::rtc_datetime_t dt;
        if (M5.Rtc.isEnabled() && M5.Rtc.getDateTime(&dt) && dt.date.year >= 2024)
          clockSetRtc(dt.date.year, dt.date.month, dt.date.date, hh, mm, 0);
        else
          clockSetRtc(2026, 1, 1, hh, mm, 0);
        ok = true;
      }
      if (ok) {
        clockSyncedByHost = true;
        prefs.putUShort("clk", (uint16_t)clockBaseMin);
        if (app == APP_MENU && !settingsOpen) drawMenu();
        Serial.printf("[dice] time=%02d:%02d\n", hh, mm);
      } else {
        Serial.println("[dice] time=err");
      }
      return;
    }
  }

  int c = Serial.read();
  if (c == 'C') { receiveCards(); return; }

  if (c == 'I') {
    Serial.printf("[dice] boot ok v4.2 board=%d players=%d cur=%d vol=%d snd=%d vc=%d\n",
                  (int)M5.getBoard(), playerCount, curPlayer, volumePct,
                  soundOn ? 1 : 0, voiceOn ? 1 : 0);
    Serial.printf("[dice] spiffs=%d cards=%d/%d rtc=%d\n", fsOk ? 1 : 0, nTruth, nDare, clockRtcOk ? 1 : 0);
    return;
  }
  if (c == 'R') { radioEnter(false); return; }
  if (c == 'P') { radioPortalStart(); return; }
  if (c == 'Z') { Serial.println("[dice] reboot"); delay(60); ESP.restart(); }
  if (c == 'D') {
    Serial.println("[dice] download mode");
    delay(120);
    // S3 必须把 USB PHY 切回 USB-Serial-JTAG，ROM 才会出现下载口
    usb_persist_restart(RESTART_BOOTLOADER);
  }

  if (c == 'r' && app == APP_DICE && mode != M_BOARD && !rolling && !settingsOpen) {
    doRoll();
  } else if (c == 'b' && !rolling) {
    if (settingsOpen) {
      settingsOpen = false;
      app = settingsReturn;
      drawApp();
    } else if (app == APP_MENU) {
      menuSel = (menuSel + 1) % MENU_N;
      drawMenu();
      Serial.printf("[dice] menu=%d\n", menuSel);
    } else if (app == APP_DICE) {
      nextMode();
    } else if (app == APP_TOOLS) {
      tool = (Tool)((tool + 1) % T_COUNT);
      toolEnter();
      Serial.printf("[dice] tool=%d\n", (int)tool);
    } else {
      App prev = app;
      app = APP_MENU;
      menuSel = menuIndexOf(prev);
      drawMenu();
      Serial.println("[dice] app=0");
    }
  } else if (c >= '1' && c <= '8' && !settingsOpen) {
    playerCount = c - '0';
    if (playerCount < 2) playerCount = 2;
    if (curPlayer >= playerCount) curPlayer = 0;
    saveState();
    if (app == APP_DICE) drawAll();
    Serial.printf("[dice] players=%d\n", playerCount);
  } else if (c == 'c') {
    clearStats();
  } else if (c == 'p') {
    printState();
  } else if (c == 'v') {
    Serial.println("[dice] testpage");
    drawTestPage();
    delay(4000);
    drawApp();
  } else if (c == 's' && !rolling) {
    if (settingsOpen) {
      settingsOpen = false;
      app = settingsReturn;
    } else {
      settingsKind = SK_DICE;
      settingsReturn = app;
      settingsOpen = true;
    }
    if (settingsOpen) drawSettings();
    else drawApp();
    Serial.printf("[dice] settings=%d sk=%d\n", settingsOpen ? 1 : 0, (int)settingsKind);
  } else if (c == 'G' && !rolling) {
    settingsKind = SK_DICE;
    settingsReturn = app;
    settingsOpen = true;
    settingsItem = 0;
    drawSettings();
    Serial.println("[dice] settings=1 sk=1");
  } else if (c == 'k' && app == APP_DICE && mode != M_BOARD && !rolling && !settingsOpen) {
    skipPlayer();
  } else if (c == 'm' && !rolling) {
    settingsOpen = false;
    app = APP_MENU;
    drawMenu();
    Serial.println("[dice] app=0");
  } else if (c == 'n' && !rolling && app == APP_MENU) {
    menuSel = (menuSel + 1) % MENU_N;
    drawMenu();
    Serial.printf("[dice] menu=%d\n", menuSel);
  } else if (c == 'e' && !rolling && app == APP_MENU) {
    enterApp(menuSel);
  } else if (c == 'd' && !rolling) {
    settingsOpen = false;
    app = APP_DICE;
    drawAll();
    Serial.println("[dice] app=1");
  } else if (c == 't' && !rolling && app == APP_TOOLS) {
    tool = (Tool)((tool + 1) % T_COUNT);
    toolEnter();
    Serial.printf("[dice] tool=%d\n", (int)tool);
  } else if (c == 'w' && !rolling && app == APP_TOOLS && tool == T_SW) {
    if (swRunning) { swAccum += millis() - swStart; swRunning = false; }
    else { swStart = millis(); swRunning = true; }
    drawStopwatch();
    Serial.printf("[dice] sw=%d ms=%lu\n", swRunning ? 1 : 0, (unsigned long)swElapsed());
  } else if (c == 'W' && app == APP_TOOLS && tool == T_SW) {
    swAccum = 0;
    swRunning = false;
    drawStopwatch();
    Serial.println("[dice] sw=0 ms=0");
  } else if (c == 'u' && !rolling && app == APP_TOOLS && tool == T_METRO) {
    bpm = (bpm >= 240) ? 40 : bpm + 5;
    saveState();
    drawMetronome();
    Serial.printf("[dice] bpm=%d\n", bpm);
  } else if (c == 'U') {
    bpm = 120;
    saveState();
    if (app == APP_TOOLS && tool == T_METRO) drawMetronome();
    Serial.printf("[dice] bpm=%d\n", bpm);
  } else if (c == '+') {
    volumePct = min(100, volumePct + 20);
    applyVolume();
    saveState();
    Serial.printf("[dice] vol=%d\n", volumePct);
  } else if (c == '-') {
    volumePct = (volumePct >= 20) ? volumePct - 20 : 0;
    applyVolume();
    saveState();
    Serial.printf("[dice] vol=%d\n", volumePct);
  } else if (c == 'o') {
    soundOn = !soundOn;
    saveState();
    if (soundOn) sfxClick();
    Serial.printf("[dice] snd=%d\n", soundOn ? 1 : 0);
  } else if (c == 'q') {
    voiceOn = !voiceOn;
    if (!voiceOn) M5.Speaker.stop();
    saveState();
    Serial.printf("[dice] vc=%d\n", voiceOn ? 1 : 0);
  } else if (c == 'f' && app == APP_DICE && mode == M_BOARD && !rolling) {
    boardPage = (boardPage + 1) % pageCount();
    drawAll();
    Serial.printf("[dice] page=%d\n", boardPage);
  } else if (c == 'j' && !rolling) {
    shakeSelfTest();
  } else if (c == 'i') {  } else if (c == 'i') {
    float ax, ay, az, gx, gy, gz;
    M5.Imu.getAccel(&ax, &ay, &az);
    M5.Imu.getGyro(&gx, &gy, &gz);
    Serial.printf("[dice] imu a=%.2f,%.2f,%.2f g=%.0f,%.0f,%.0f\n", ax, ay, az, gx, gy, gz);
  }
}

static void drawHandShape(int tipX, int tipY, int dir, uint16_t c) {
  struct Part { int8_t lx, ly; uint8_t w, h, r; };
  static const Part parts[] = {
    { -62,   2, 24, 16, 3 },   // 前臂
    { -38,  -5, 16, 28, 6 },   // 手掌
    { -36, -16,  9, 15, 4 },   // 拇指
    { -26,   4, 16,  5, 2 },   // 蜷指 1
    { -26,  10, 16,  5, 2 },   // 蜷指 2
    { -26,  16, 14,  5, 2 },   // 蜷指 3
    { -26,  -3, 26,  6, 3 },   // 食指
  };
  for (auto& p : parts) {
    int x = (dir > 0) ? tipX + p.lx : tipX - p.lx - p.w;
    M5.Lcd.fillRoundRect(x, tipY + p.ly, p.w, p.h, p.r, c);
  }
}

// 诺基亚风格「牵手」开机动画（竖屏）
static void bootAnimation() {
  const uint16_t BG = 0xEF7E;      // 浅灰白
  const uint16_t NAVY = 0x094B;    // 深海军蓝
  const uint16_t NBLUE = 0x02B4;   // 诺基亚蓝
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(BG);

  // 双手从两侧靠拢
  uint32_t t0 = millis();
  while (true) {
    uint32_t t = millis() - t0;
    if (t >= 850) break;
    float p = t / 850.0f;
    float e = 1.0f - powf(1.0f - p, 3.0f);
    int lt = -24 + (int)((67 + 24) * e);
    int rt = 160 - (int)((160 - 68) * e);
    int bob = (int)(sinf(p * 9.4f) * 2.0f);
    M5.Lcd.fillScreen(BG);
    drawHandShape(lt, 110 + bob, +1, NAVY);
    drawHandShape(rt, 110 - bob, -1, NAVY);
    delay(16);
  }

  // 指尖相触 + 火花涟漪
  for (int i = 0; i < 8; ++i) {
    M5.Lcd.fillScreen(BG);
    drawHandShape(67, 110, +1, NAVY);
    drawHandShape(68, 110, -1, NAVY);
    if (i < 4) {
      int r = 2 + i * 2;
      M5.Lcd.drawCircle(67, 110, r, NBLUE);
      M5.Lcd.fillCircle(67, 110, 2, NBLUE);
    }
    delay(45);
  }
  if (soundOn) {
    M5.Speaker.tone(660, 60); delay(70);
    M5.Speaker.tone(880, 90);
  }
  delay(120);

  // JARVIS 像素字逐字出现
  const char* logo = "JARVIS";
  int lx0 = (PW - pixelTextWidth(logo, 3)) / 2;
  char buf[8] = { 0 };
  int n = 0;
  for (const char* p = logo; *p; ++p) {
    buf[n++] = *p;
    buf[n] = 0;
    drawPixelText(buf, lx0, 170, 3, NBLUE);
    if (soundOn) M5.Speaker.tone(1200 + n * 60, 16);
    delay(80);
  }
  M5.Lcd.fillRect(lx0, 170 + 7 * 3 + 6, pixelTextWidth(logo, 3), 2, NBLUE);
  if (soundOn) {
    M5.Speaker.tone(988, 60); delay(80);
    M5.Speaker.tone(1319, 90);
  }
  delay(650);
}

void setup() {
  auto cfg = M5.config();
  cfg.output_power = false;
  cfg.internal_imu = true;
  cfg.internal_spk = true;
  cfg.serial_baudrate = 0;
  M5.begin(cfg);
  drawGfx = &M5.Lcd;   // 全局构造期无法取 &M5.Lcd，这里补上

  // USB 复合设备：CDC 串口 + USB 麦克风 + HID 键盘
  Serial.begin(115200);
  USB.productName("M5 Voice Stick");
  USB.manufacturerName("M5Stack");
  USB.begin();
  Serial.setRxBufferSize(2048);
  Serial.begin(115200);

  M5.Lcd.setRotation(1);
  M5.Lcd.setBrightness(140);
  M5.Speaker.setVolume(90);

  randomSeed(esp_random());

  prefs.begin("dice", false);
  loadState();
  applyVolume();

  Serial.printf("[dice] boot ok v4.2 board=%d players=%d cur=%d vol=%d snd=%d vc=%d\n",
                (int)M5.getBoard(), playerCount, curPlayer, volumePct,
                soundOn ? 1 : 0, voiceOn ? 1 : 0);

  fsOk = SPIFFS.begin(false);
  if (!fsOk) {
    Serial.println("[dice] spiffs format...");
    fsOk = SPIFFS.begin(true);
  }
  loadCards();
  Serial.printf("[dice] spiffs=%d cards=%d/%d\n", fsOk ? 1 : 0, nTruth, nDare);

  battery = M5.Power.getBatteryLevel();

  clockInit();
  app = APP_MENU;
  menuSel = 0;
  drawMenu();
  inputLockUntil = millis() + 1200;
}

void loop() {
  M5.update();
  handleSerial();

  static App prevApp = APP_MENU;
  if (prevApp == APP_RADIO && app != APP_RADIO) radioExit();
  prevApp = app;

  static uint32_t lastBeat = 0;
  if (millis() - lastBeat > 5000) {
    lastBeat = millis();
    Serial.printf("[dice] alive app=%d mode=%d p=%d\n", (int)app, (int)mode, curPlayer + 1);
  }

  static uint32_t lastBatt = 0;
  if (!rolling && !settingsOpen && (app == APP_DICE || app == APP_TOOLS) && millis() - lastBatt > 15000) {
    lastBatt = millis();
    int b = M5.Power.getBatteryLevel();
    if (b >= 0 && b != battery) {
      battery = b;
      drawTopBarApp();
    }
  }

  bool locked = millis() < inputLockUntil;
  if (locked) {
    delay(10);
    return;
  }

  // 长按 B: 设置页内=返回 / 菜单=进设置 / 应用内=回菜单
  if (!rolling) {
    if (M5.BtnB.pressedFor(700) && !bLongUsed && !comboUsed) {
      bLongUsed = true;
      sfxClick();
      if (settingsOpen) {
        settingsOpen = false;
        app = settingsReturn;
        drawApp();
      } else if (app == APP_MENU) {
        settingsOpen = true;
        settingsKind = SK_DICE;
        settingsReturn = APP_MENU;
        drawSettings();
      } else {
        App prev = app;
        app = APP_MENU;
        menuSel = menuIndexOf(prev);
        drawMenu();
      }
    }
    if (M5.BtnB.wasReleased()) {
      if (!bLongUsed) {
        if (settingsOpen) {
          settingsItem = (settingsItem + 1) % 4;
          sfxClick();
          drawSettings();
        } else if (app == APP_MENU) {
          menuSel = (menuSel + 1) % MENU_N;
          sfxClick();
          drawMenu();
        } else if (app == APP_DICE) {
          if (!comboUsed) nextMode();
        } else if (app == APP_TOOLS) {
          tool = (Tool)((tool + 1) % T_COUNT);
          sfxClick();
          toolEnter();
        } else if (app == APP_RADIO) {
          radioNext();
        } else {
          App prev = app;
          app = APP_MENU;
          menuSel = menuIndexOf(prev);
          drawMenu();
        }
      }
      bLongUsed = false;
    }
  }

  if (settingsOpen) {
    if (M5.BtnA.wasPressed()) settingsAdjust();
    delay(10);
    return;
  }

  radioTick();

  // 工具运行态刷新
  if (!rolling && app == APP_TOOLS) {
    static uint32_t lastToolDraw = 0;
    if (tool == T_SW && swRunning && millis() - lastToolDraw > 100) {
      lastToolDraw = millis();
      drawStopwatch();
    } else if (tool == T_LEVEL && millis() - lastToolDraw > 60) {
      lastToolDraw = millis();
      drawLevel();
    } else if (tool == T_METRO) {
      metronomeTick();
    }
  }

  if (!rolling) {
    if (app == APP_MENU) {
      if (M5.BtnA.wasPressed()) {
        sfxClick();
        enterApp(menuSel);
      }
    } else if (app == APP_DICE) {
      if (mode == M_BOARD) {
        if (M5.BtnA.pressedFor(1500)) {
          clearStats();
        } else if (M5.BtnA.wasPressed()) {
          boardPage = (boardPage + 1) % pageCount();
          sfxClick();
          drawAll();
        }
      } else {
        bool both = M5.BtnA.isPressed() && M5.BtnB.isPressed();
        if (both && !comboUsed) {
          comboUsed = true;
          skipPlayer();
        } else {
          if (M5.BtnA.wasPressed() || shakeDetect()) {
            aPending = true;
            aPendingAt = millis();
          }
          if (aPending && millis() - aPendingAt > 130) {
            aPending = false;
            doRoll();
          }
        }
      }
    } else if (app == APP_TOOLS) {
      if (tool == T_SW) {
        if (M5.BtnA.pressedFor(800) && !aLongUsed) {
          aLongUsed = true;
          if (swRunning) {          // 计次
            uint32_t el = swElapsed();
            swLap = el - swLapBase;
            swLapBase = el;
          } else {                  // 清零
            swRunning = false;
            swAccum = 0;
            swLap = 0;
            swLapBase = 0;
          }
          sfxClick();
          drawStopwatch();
        } else if (M5.BtnA.wasReleased()) {
          if (!aLongUsed) {
            if (swRunning) { swAccum += millis() - swStart; swRunning = false; }
            else { swStart = millis(); swRunning = true; }
            sfxClick();
            drawStopwatch();
          }
        }
      } else if (tool == T_LEVEL) {
        if (M5.BtnA.pressedFor(800) && !aLongUsed) {
          aLongUsed = true;
          float ax, ay, az;
          if (M5.Imu.getAccel(&ax, &ay, &az)) {
            lvBaseX = ax;
            lvBaseY = ay;
            saveState();
          }
          sfxClick();
          drawLevel();
        }
      } else if (tool == T_METRO) {
        if (M5.BtnA.pressedFor(800) && !aLongUsed) {
          aLongUsed = true;
          bpm = 120;
          saveState();
          sfxClick();
          drawMetronome();
        } else if (M5.BtnA.wasPressed()) {
          tapTempo();
        }
      }
    } else if (app == APP_RADIO) {
      if (M5.BtnA.pressedFor(700) && !aLongUsed) {
        aLongUsed = true;
        radioVolumeUp();
      } else if (M5.BtnA.wasReleased() && !aLongUsed) {
        if (radioState == 0) radioPortalStart();
        else radioToggle();
      }
    }
  }

  if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) comboUsed = false;
  if (!M5.BtnA.isPressed()) aLongUsed = false;

  delay(10);
}
