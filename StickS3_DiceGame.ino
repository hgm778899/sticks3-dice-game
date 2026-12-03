/*
 * ─────────────────────────────────────────────────────────────
 *  StickS3 骰子喝酒 · v4.0
 * ─────────────────────────────────────────────────────────────
 *
 *  硬件 : M5Stack StickS3 (K150)
 *         ESP32-S3 / ST7789P3 135x240 / BMI270 IMU
 *         KEY1=G11(BtnA) / KEY2=G12(BtnB) / ES8311 扬声器
 *
 *  应用 :
 *    · 骰子喝酒  摇一摇或按A掷两颗骰，按规则喝酒，轮流坐庄
 *    · 口袋先知  16 题 MBTI 性格测试，出 4 字类型 + 中文解读
 *    · NFC 读写  Grove NFC(WS1850S/MFRC522@0x28) 读 UID / 读写 NDEF 文本
 *    · 语音输入棒 USB 麦克风 + HID 键盘（录音经主机转写，B 键 Cmd+V 粘贴）
 *    · 工具包    秒表 / 水平仪 / 节拍器
 *    · A+B 组合键 跳过当前玩家（骰子）
 *    · B 短按 切换 / B 长按 设置或返回
 *
 *  v4.0 变更 :
 *    · 移除飞机大战、旧语音输入
 *    · 新增 MBTI / NFC / USB 语音棒；USB 复合设备 UAC 麦克风 + HID 键盘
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
#include "soc/rtc_cntl_reg.h"

// v4.0：串口也走 TinyUSB 复合设备（CDC + UAC 麦克风 + HID 键盘）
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
enum App : uint8_t { APP_MENU = 0, APP_DICE, APP_MBTI, APP_NFC, APP_MIC, APP_TOOLS, APP_COUNT };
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
static char mbtiCode[5] = "----";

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
  prefs.putString("mbti", mbtiCode);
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
  String mt = prefs.getString("mbti", "----");
  if (mt.length() == 4) { strncpy(mbtiCode, mt.c_str(), 4); mbtiCode[4] = 0; }
  else strcpy(mbtiCode, "----");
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
static void drawBatteryPortrait() {
  M5.Lcd.drawRect(116, 5, 12, 7, 0x6A6F7A);
  M5.Lcd.fillRect(128, 7, 2, 3, 0x6A6F7A);
  if (battery >= 0) {
    int w = battery * 10 / 100;
    if (w < 1) w = 1;
    M5.Lcd.fillRect(117, 6, w, 5, battery <= 20 ? 0xFF5A5A : 0xBFD0E0);
    char b[6];
    snprintf(b, sizeof(b), "%d", battery);
    cnDrawRight(112, 0, b, 0x6A6F7A, false);
  }
}

// 菜单位置 → 应用
static const uint8_t MENU_APPS[5] = { APP_DICE, APP_MBTI, APP_NFC, APP_MIC, APP_TOOLS };
static const char* MENU_NAMES[5] = { "骰子喝酒", "口袋先知", "NFC 读写", "语音输入棒", "工具包" };

static uint8_t menuPos(App a) {
  for (int i = 0; i < 5; ++i) if (MENU_APPS[i] == a) return i;
  return 0;
}

static void drawMenuIconLine(int i, int x, int y, uint16_t c) {
  if (i == 0) {              // 骰子线框
    M5.Lcd.drawRoundRect(x, y, 18, 18, 4, c);
    M5.Lcd.fillCircle(x + 6, y + 6, 2, c);
    M5.Lcd.fillCircle(x + 12, y + 12, 2, c);
  } else if (i == 1) {       // 先知（水晶球）
    M5.Lcd.drawCircle(x + 9, y + 10, 8, c);
    M5.Lcd.fillTriangle(x + 9, y + 4, x + 12, y + 10, x + 6, y + 10, c);
    M5.Lcd.drawFastHLine(x + 2, y + 19, 14, c);
  } else if (i == 2) {       // NFC 波纹
    M5.Lcd.drawCircle(x + 4, y + 9, 3, c);
    M5.Lcd.drawCircle(x + 4, y + 9, 8, 0x39E7);
    M5.Lcd.drawCircle(x + 4, y + 9, 13, 0x2124);
  } else if (i == 3) {       // 麦克风线框
    M5.Lcd.drawRoundRect(x + 5, y, 7, 12, 3, c);
    M5.Lcd.drawCircle(x + 8, y + 11, 6, c);
    M5.Lcd.drawFastVLine(x + 8, y + 17, 3, c);
  } else {                   // 工具（滑杆）
    M5.Lcd.drawFastHLine(x, y + 4, 18, c);
    M5.Lcd.fillCircle(x + 6, y + 4, 2, c);
    M5.Lcd.drawFastHLine(x, y + 13, 18, c);
    M5.Lcd.fillCircle(x + 12, y + 13, 2, c);
  }
}

static void drawMenu() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x0000);

  M5.Lcd.fillGradientRect(0, 0, PW, 34, 0x2945, 0x0000,
                          lgfx::v1::fill_style_t::vertical_linear);
  M5.Lcd.drawFastHLine(0, 33, PW, 0xFD20);
  {
    uint8_t hh, mm;
    clockGet(hh, mm);
    char tb[8];
    snprintf(tb, sizeof(tb), "%02u:%02u", hh, mm);
    cnDraw(10, 4, tb, clockSyncedByHost ? 0xFFFFFF : 0x9AA3B2, true);
  }
  drawBatteryPortrait();

  for (int i = 0; i < 5; ++i) {
    int y = 36 + i * 37;
    bool sel = (i == menuSel);
    M5.Lcd.fillRect(0, y, PW, 33, 0x0000);
    if (sel) {
      M5.Lcd.fillRect(6, y, PW - 12, 33, 0x18E3);
      M5.Lcd.fillRect(6, y, 3, 33, 0xFD20);
    }
    uint16_t ic = sel ? 0xFD20 : 0x9CF3;
    uint16_t tc = sel ? 0xFFFFFF : 0xC8C8C8;
    drawMenuIconLine(i, 18, y + 8, ic);
    cnDraw(46, y + 7, MENU_NAMES[i], tc, false);
    if (sel) cnDrawRight(122, y + 7, ">", 0xFD20, false);
    M5.Lcd.drawFastHLine(0, y + 34, PW, 0x2124);
  }
  cnDrawCenterAt(PW / 2, 221, "B换项  A进入", 0x8410, false);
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

/* ═════════════ 口袋先知 · MBTI 性格测试 ═════════════ */
#define MBTI_N 16

struct MbtiQ { uint8_t axis; const char* a; const char* b; };
// axis 0=EI 1=SN 2=TF 3=JP ；A 选项记第一个极
static const MbtiQ MBTI_Q[MBTI_N] = {
  { 0, "再聊一会儿",       "赶紧回家充电" },
  { 0, "主动开口打招呼",   "等对方先说话" },
  { 0, "出门找人逛逛",     "一个人待着更舒服" },
  { 0, "边说边理清思路",   "想清楚再开口" },
  { 1, "亲眼看到的事实",   "直觉和可能性" },
  { 1, "按步骤反复练",     "先弄懂原理" },
  { 1, "务实、讲细节",     "爱幻想、跳跃" },
  { 1, "具体发生了什么",   "整体给我的感觉" },
  { 2, "先帮他分析问题",   "先安慰他的情绪" },
  { 2, "逻辑上对不对",     "大家心里舒不舒服" },
  { 2, "先看有没有道理",   "先觉得有点难过" },
  { 2, "有能力的人",       "温暖的人" },
  { 3, "提前排好计划",     "走到哪算哪" },
  { 3, "没做完会不踏实",   "到时候再说" },
  { 3, "整齐有序",         "乱但找得到" },
  { 3, "有点被打乱",       "觉得挺有意思" },
};

struct MbtiT { const char* code; const char* name; const char* desc; };
static const MbtiT MBTI_T[16] = {
  { "INTJ", "建筑师", "独立想得远，爱拆解复杂问题。" },
  { "INTP", "学者",   "好奇爱琢磨原理，讨厌被规矩绑。" },
  { "ENTJ", "指挥官", "目标清楚行动快，喜欢掌控全局。" },
  { "ENTP", "辩论家", "点子多，爱抬杠，最怕一成不变。" },
  { "INFJ", "提倡者", "敏感有理想，愿为在意的人付出。" },
  { "INFP", "调停者", "温和重感受，心里有个小世界。" },
  { "ENFJ", "主人公", "会照顾人，擅长把气氛带起来。" },
  { "ENFP", "竞选者", "热情想象足，容易被新鲜事点燃。" },
  { "ISTJ", "物流师", "靠谱守规则，答应的事一定做到。" },
  { "ISFJ", "守卫者", "细心体贴，先照顾别人的感受。" },
  { "ESTJ", "总经理", "讲效率重秩序，喜欢把事落地。" },
  { "ESFJ", "执政官", "热心重关系，是团队里的黏合剂。" },
  { "ISTP", "鉴赏家", "冷静手巧，遇事不慌先动手。" },
  { "ISFP", "探险家", "随性审美在线，喜欢活在当下。" },
  { "ESTP", "企业家", "胆大反应快，想到就立刻去做。" },
  { "ESFP", "表演者", "开朗爱热闹，天生的气氛担当。" },
};

static const char* MBTI_POLE[4][2] = { { "E", "I" }, { "S", "N" }, { "T", "F" }, { "J", "P" } };

static uint8_t mbtiIdx = 0;
static uint8_t mbtiCnt[4] = { 0, 0, 0, 0 };
static bool mbtiDone = false;
static void mbtiReset() {
  mbtiIdx = 0;
  memset(mbtiCnt, 0, sizeof(mbtiCnt));
  mbtiDone = false;
  strcpy(mbtiCode, "----");
}

static void drawMbti() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x000000);
  M5.Lcd.fillGradientRect(0, 0, PW, 26, 0x2945, 0x000000,
                          lgfx::v1::fill_style_t::vertical_linear);
  M5.Lcd.drawFastHLine(0, 25, PW, 0xFD20);
  cnDraw(8, 3, "口袋先知", 0xFFFFFF, true);

  char b[16];
  if (!mbtiDone) {
    snprintf(b, sizeof(b), "%u/%d", (unsigned)(mbtiIdx + 1), MBTI_N);
    cnDrawRight(126, 3, b, 0x9AA3B2, false);

    // 进度条
    int pw2 = (PW - 20) * mbtiIdx / MBTI_N;
    M5.Lcd.fillRect(10, 28, PW - 20, 3, 0x1A2430);
    if (pw2 > 0) M5.Lcd.fillRect(10, 28, pw2, 3, 0xFD20);

    cnDrawCenterAt(PW / 2, 38, "更像哪一个?", 0x9AA3B2, false);

    for (int i = 0; i < 2; ++i) {
      int y = 58 + i * 76;
      M5.Lcd.fillRoundRect(7, y, 121, 68, 8, 0x101018);
      M5.Lcd.drawRoundRect(7, y, 121, 68, 8, 0x2A2A32);
      M5.Lcd.fillRoundRect(13, y + 8, 18, 18, 5, 0x1E2836);
      cnDraw(17, y + 8, i == 0 ? "A" : "B", 0xFD20, false);
      cnDrawWrapped(i == 0 ? MBTI_Q[mbtiIdx].a : MBTI_Q[mbtiIdx].b,
                    13, y + 34, 108, 18, 0xEAF2FF, false);
    }
    cnDrawCenterAt(PW / 2, 212, "A 选上   B 选下", 0x6A7280, false);
    cnDrawCenterAt(PW / 2, 228, "长按B 退出", 0x4A5260, false);
    return;
  }

  const MbtiT* t = nullptr;
  for (int i = 0; i < 16; ++i)
    if (strcmp(MBTI_T[i].code, mbtiCode) == 0) t = &MBTI_T[i];

  M5.Lcd.fillRoundRect(8, 32, PW - 16, 54, 10, 0x101018);
  M5.Lcd.drawRoundRect(8, 32, PW - 16, 54, 10, 0x2A2A32);
  cnDrawCenterAt(PW / 2, 36, mbtiCode, 0xFD20, true);
  if (t) cnDrawCenterAt(PW / 2, 64, t->name, 0xEAF2FF, false);

  for (int i = 0; i < 4; ++i) {
    int y = 96 + i * 16;
    cnDraw(8, y, MBTI_POLE[i][0], 0x8FD7FF, false);
    cnDrawRight(126, y, MBTI_POLE[i][1], 0x8FD7FF, false);
    M5.Lcd.fillRect(24, y + 5, 87, 5, 0x1A2430);
    int w = 87 * mbtiCnt[i] / 4;
    if (w > 0) M5.Lcd.fillRect(24, y + 5, w, 5, 0xFD20);
  }

  if (t) cnDrawWrapped(t->desc, 10, 166, 115, 18, 0xC8D2E0, false);

  cnDrawCenterAt(PW / 2, 208, "A 重新测", 0x9AA3B2, false);
  cnDrawCenterAt(PW / 2, 226, "长按B 返回", 0x4A5260, false);
}

static void mbtiAnswer(uint8_t side) {
  if (mbtiDone) { mbtiReset(); sfxClick(); drawMbti(); return; }
  if (mbtiIdx >= MBTI_N) return;
  if (side == 0) mbtiCnt[MBTI_Q[mbtiIdx].axis]++;
  mbtiIdx++;
  sfxClick();
  if (mbtiIdx >= MBTI_N) {
    for (int i = 0; i < 4; ++i)
      mbtiCode[i] = (mbtiCnt[i] >= 2) ? MBTI_POLE[i][0][0] : MBTI_POLE[i][1][0];
    mbtiCode[4] = 0;
    mbtiDone = true;
    saveState();
    if (soundOn) M5.Speaker.tone(1568, 80);
    Serial.printf("[dice] mbti result=%s\n", mbtiCode);
  } else {
    Serial.printf("[dice] mbti q=%d\n", mbtiIdx);
  }
  drawMbti();
}

static void mbtiEnter() {
  app = APP_MBTI;
  if (mbtiDone) { mbtiReset(); }
  else if (mbtiIdx >= MBTI_N) { mbtiReset(); }
  drawMbti();
}

/* ═════════════ GroveNFC 读写 ═════════════ */
#define NFC_ADDR 0x28

static bool nfcReady = false;
static bool nfcHasCard = false;
static uint8_t nfcUid[7];
static uint8_t nfcUidLen = 0;
static char nfcText[48] = "";
static char nfcMsg[40] = "";
static uint16_t nfcMsgColor = 0x6A7280;

static bool nfcW(uint8_t reg, uint8_t v) {
  return M5.Ex_I2C.writeRegister8((uint8_t)NFC_ADDR, (uint8_t)((reg << 1) & 0x7E), v, 100000);
}

static bool nfcR(uint8_t reg, uint8_t* v) {
  *v = M5.Ex_I2C.readRegister8((uint8_t)NFC_ADDR, (uint8_t)(((reg << 1) & 0x7E) | 0x80), 100000);
  return true;
}

static bool nfcProbe() {
  static bool busUp = false;
  if (!busUp) {
    busUp = M5.Ex_I2C.begin();   // StickS3 Grove: SDA=9 SCL=10
  }
  if (!busUp) return false;
  uint8_t v = 0;
  if (!nfcR(0x37, &v)) return false;
  return (v != 0x00 && v != 0xFF);
}

static void nfcInit() {
  nfcW(0x01, 0x0F); delay(60);
  nfcW(0x2A, 0x8D);
  nfcW(0x2B, 0x3E);
  nfcW(0x2C, 0x1E);
  nfcW(0x2D, 0x00);
  nfcW(0x15, 0x40);
  nfcW(0x11, 0x3D);
  nfcW(0x14, 0x03);
}

static bool nfcXfer(const uint8_t* s, uint8_t sl, uint8_t* r, uint8_t* rl, uint16_t to = 50) {
  nfcW(0x0A, 0x80);
  for (uint8_t i = 0; i < sl; ++i) nfcW(0x09, s[i]);
  nfcW(0x01, 0x0C);
  uint32_t t0 = millis();
  uint8_t irq = 0;
  while (millis() - t0 < to) {
    if (!nfcR(0x04, &irq)) return false;
    if (irq & 0x30) break;
    delay(1);
  }
  if (!(irq & 0x20)) return false;
  uint8_t n = 0;
  if (!nfcR(0x0A, &n)) return false;
  if (n > *rl) n = *rl;
  for (uint8_t i = 0; i < n; ++i)
    if (!nfcR(0x09, &r[i])) return false;
  *rl = n;
  return n > 0;
}

static bool nfcAnticoll(uint8_t sel, uint8_t* out, uint8_t* outLen) {
  uint8_t f[2] = { sel, 0x20 };
  uint8_t buf[8];
  uint8_t bn = sizeof(buf);
  if (!nfcXfer(f, 2, buf, &bn, 40) || bn < 5) return false;
  *outLen = bn;
  memcpy(out, buf, bn);
  return true;
}

static bool nfcReadCard() {
  if (!nfcReady) return false;
  nfcInit();
  uint8_t atqa[2];
  uint8_t an = sizeof(atqa);
  uint8_t req = 0x26;
  if (!nfcXfer(&req, 1, atqa, &an, 30)) {
    nfcHasCard = false;
    return false;
  }
  uint8_t buf[8];
  uint8_t bn = 0;
  if (!nfcAnticoll(0x93, buf, &bn)) {
    nfcHasCard = false;
    return false;
  }
  if (buf[0] == 0x88) {          // 7 字节 UID 级联
    uint8_t b2[8];
    uint8_t b2n = 0;
    if (!nfcAnticoll(0x95, b2, &b2n) || b2n < 5) {
      nfcHasCard = false;
      return false;
    }
    nfcUid[0] = buf[1];
    nfcUid[1] = buf[2];
    nfcUid[2] = buf[3];
    nfcUid[3] = b2[0];
    nfcUid[4] = b2[1];
    nfcUid[5] = b2[2];
    nfcUid[6] = b2[3];
    nfcUidLen = 7;
  } else {
    memcpy(nfcUid, buf, 4);
    nfcUidLen = 4;
  }
  nfcHasCard = true;
  return true;
}

// 读 NTAG 第 4 页起的 NDEF 文本（一条短消息）
static bool nfcReadText() {
  nfcText[0] = 0;
  if (!nfcHasCard || nfcUidLen != 7) return false;
  uint8_t f[2] = { 0x30, 0x04 };
  uint8_t d[16];
  uint8_t dn = sizeof(d);
  if (!nfcXfer(f, 2, d, &dn, 60) || dn < 8) return false;
  int p = 0;
  while (p < dn && d[p] != 0x03 && d[p] != 0x00) ++p;
  if (p >= dn || d[p] != 0x03) return false;
  int len = d[p + 1];
  int rp = p + 2;
  if (len > 0 && rp + 2 < dn && (d[rp] & 0x07) != 0) {
    int status = d[rp + 3];
    int lang = status & 0x3F;
    int tp = rp + 4 + lang;
    int tl = d[rp + 2] - 1 - lang;
    if (tl > 0 && tp + tl <= dn && tl < (int)sizeof(nfcText)) {
      memcpy(nfcText, d + tp, tl);
      nfcText[tl] = 0;
      return true;
    }
  }
  return false;
}

static bool nfcWriteText() {
  if (!nfcHasCard || nfcUidLen != 7) return false;
  const char* txt = "M5StickS3";
  int tl = strlen(txt);
  uint8_t msg[32];
  int n = 0;
  msg[n++] = 0xD1;                 // MB/ME + TNF well-known
  msg[n++] = 0x01;                 // type length
  msg[n++] = (uint8_t)(tl + 3);    // payload length
  msg[n++] = 'T';                  // text record
  msg[n++] = 0x02;                 // UTF-8 + lang len 2
  msg[n++] = 'e';
  msg[n++] = 'n';
  memcpy(msg + n, txt, tl);
  n += tl;

  uint8_t page[24];
  int pn = 0;
  page[pn++] = 0x03;
  page[pn++] = (uint8_t)n;
  memcpy(page + pn, msg, n);
  pn += n;
  page[pn++] = 0xFE;
  while (pn % 4) page[pn++] = 0x00;

  for (int i = 0; i < pn; i += 4) {
    uint8_t dummy[4];
    uint8_t dl = sizeof(dummy);
    uint8_t f[6] = { 0xA2, (uint8_t)(4 + i / 4), page[i], page[i + 1], page[i + 2], page[i + 3] };
    if (!nfcXfer(f, 6, dummy, &dl, 60)) return false;
  }
  return true;
}

static void drawNfc() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x000000);
  M5.Lcd.fillGradientRect(0, 0, PW, 26, 0x2945, 0x000000,
                          lgfx::v1::fill_style_t::vertical_linear);
  M5.Lcd.drawFastHLine(0, 25, PW, 0xFD20);
  cnDraw(8, 3, "NFC 读写", 0xFFFFFF, true);
  M5.Lcd.fillCircle(122, 12, 4, nfcReady ? 0x39E75F : 0xFD8040);

  if (!nfcReady) {
    M5.Lcd.drawCircle(PW / 2, 74, 24, 0x3A4A60);
    M5.Lcd.drawCircle(PW / 2, 74, 30, 0x243244);
    cnDrawCenterAt(PW / 2, 66, "NFC", 0x5A6A80, true);
    cnDrawCenterAt(PW / 2, 116, "未检测到模块", 0xFD8040, false);
    cnDrawCenterAt(PW / 2, 140, "接 Grove 口", 0x9AA3B2, false);
    cnDrawCenterAt(PW / 2, 158, "(PORT.A  SDA9 SCL10)", 0x556070, false);
    cnDrawCenterAt(PW / 2, 200, "A 重新检测", 0xEAF2FF, false);
    cnDrawCenterAt(PW / 2, 224, "长按B 返回", 0x4A5260, false);
    return;
  }

  // 卡片图标
  M5.Lcd.drawRoundRect(18, 34, 99, 52, 8, 0x2A3648);
  M5.Lcd.fillRoundRect(18, 34, 99, 14, 8, 0x1A2430);
  M5.Lcd.fillCircle(26, 41, 3, 0xFD20);

  if (nfcHasCard) {
    char b[40];
    b[0] = 0;
    for (int i = 0; i < nfcUidLen; ++i) {
      char t[4];
      snprintf(t, sizeof(t), "%02X%s", nfcUid[i], (i + 1 < nfcUidLen) ? " " : "");
      strncat(b, t, sizeof(b) - strlen(b) - 1);
    }
    cnDrawCenterAt(PW / 2, 56, b, 0xEAF2FF, false);
    cnDrawCenterAt(PW / 2, 74, nfcUidLen == 7 ? "NTAG / 7字节" : "Mifare / 4字节", 0x7A8698, false);
    if (nfcText[0]) {
      M5.Lcd.fillRoundRect(8, 92, PW - 16, 44, 6, 0x101018);
      M5.Lcd.drawRoundRect(8, 92, PW - 16, 44, 6, 0x243244);
      cnDrawWrapped(nfcText, 14, 98, 107, 17, 0x8FE0A0, false);
    } else {
      cnDrawCenterAt(PW / 2, 110, "无文本记录", 0x556070, false);
    }
  } else {
    cnDrawCenterAt(PW / 2, 56, "未检测到卡片", 0x7A8698, false);
    cnDrawCenterAt(PW / 2, 74, "贴到感应区", 0x556070, false);
  }

  cnDrawCenterAt(PW / 2, 148, nfcMsg, nfcMsgColor, false);

  cnDrawCenterAt(PW / 2, 178, "A 读卡", 0xEAF2FF, false);
  cnDrawCenterAt(PW / 2, 196, "长按A 写入文本", 0x9AA3B2, false);
  cnDrawCenterAt(PW / 2, 214, "长按B 返回", 0x4A5260, false);
}

static void nfcEnter() {
  app = APP_NFC;
  nfcReady = nfcProbe();
  nfcHasCard = false;
  nfcText[0] = 0;
  snprintf(nfcMsg, sizeof(nfcMsg), "%s", nfcReady ? "模块就绪" : "无模块");
  nfcMsgColor = nfcReady ? 0x39E75F : 0xFD8040;
  drawNfc();
  Serial.printf("[dice] nfc probe=%d\n", nfcReady ? 1 : 0);
}

/* ═════════════ 语音输入棒（USB 麦 + HID 键盘） ═════════════ */
static USBAudioCard usbMic(16000, UAC_BPS_16, UAC_SPK_NONE, UAC_MIC_MONO);
static USBHIDKeyboard usbKb;

static const size_t MIC_CHUNK = 1600;       // 0.1s @16kHz
static const size_t MIC_MAX = 16000 * 8;    // 8s
static int16_t* micBuf = nullptr;
static volatile size_t micDone = 0;
static volatile bool micActive = false;
static bool voiceRec = false;
static uint32_t voiceWarmUntil = 0;
static uint32_t voiceStartMs = 0;
static size_t voicePushed = 0;
static uint32_t voiceLastDraw = 0;
static char voiceText[96] = "";
static uint32_t voiceTextAt = 0;
static uint32_t hostSeenMs = 0;
static bool voiceWaiting = false;
static uint8_t wave[48];
static uint8_t waveIdx = 0;
static uint8_t voiceLevel = 0;
static bool usbMicOn = false;
static bool usbHidOn = false;

static void micReleaseCb(void*, void*, size_t len) {
  if (!micActive) return;
  size_t done = micDone + len;
  micDone = done;
  if (done + MIC_CHUNK <= MIC_MAX)
    M5.Mic.record(micBuf + done, MIC_CHUNK, 16000);
}

static void voiceExit() {
  micActive = false;
  voiceRec = false;
  if (M5.Mic.isRunning()) M5.Mic.end();
}

static void drawMicIcon(int x, int y, uint16_t c) {
  M5.Lcd.fillRoundRect(x + 4, y, 8, 13, 4, c);
  M5.Lcd.drawCircle(x + 8, y + 10, 7, c);
  M5.Lcd.fillRect(x + 7, y + 17, 2, 4, c);
  M5.Lcd.fillRect(x + 3, y + 21, 10, 2, c);
}

static void updateWave() {
  if (!micBuf || micDone < 400) return;
  size_t from = micDone - 400;
  float rms = 0;
  int cnt = 0;
  for (size_t i = from; i < micDone; i += 8, ++cnt) rms += abs(micBuf[i]);
  rms = cnt ? rms / cnt : 0;
  int h = (int)(rms / 18.0f);
  if (h > 28) h = 28;
  voiceLevel = (uint8_t)h;
  wave[waveIdx] = (uint8_t)h;
  waveIdx = (waveIdx + 1) % 48;
}

static void drawMicApp() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x000000);
  M5.Lcd.fillGradientRect(0, 0, PW, 26, 0x2945, 0x000000,
                          lgfx::v1::fill_style_t::vertical_linear);
  M5.Lcd.drawFastHLine(0, 25, PW, 0xFD20);
  cnDraw(8, 3, "语音输入棒", 0xFFFFFF, true);
  bool hostOn = hostSeenMs && (millis() - hostSeenMs < 5000);
  M5.Lcd.fillCircle(122, 12, 4, hostOn ? 0x39E75F : 0xFD8040);

  // 麦克风圆钮
  int cx = PW / 2, cy = 62, R = 26;
  uint16_t ring = voiceRec ? 0xFF4040 : (voiceWaiting ? 0xFDCB60 : 0xFD20);
  M5.Lcd.fillCircle(cx, cy, R + 5, 0x0B1118);
  M5.Lcd.drawCircle(cx, cy, R + 3, 0x1C2836);
  if (voiceRec) {
    int pr = R + 8 + (int)(3.0f * sinf(millis() / 120.0f));
    M5.Lcd.drawCircle(cx, cy, pr, 0x5A2020);
  }
  M5.Lcd.fillCircle(cx, cy, R, 0x101820);
  M5.Lcd.drawCircle(cx, cy, R, ring);
  drawMicIcon(cx - 6, cy - 11, ring);

  char b[28];
  uint16_t sc = 0xE8EDF5;
  if (voiceRec) {
    snprintf(b, sizeof(b), "录音 %.1fs", (millis() - voiceStartMs) / 1000.0f);
    sc = 0xFF7070;
  } else if (millis() < voiceWarmUntil) {
    snprintf(b, sizeof(b), "麦克风预热");
    sc = 0xB8C2D4;
  } else if (voiceWaiting) {
    snprintf(b, sizeof(b), "转写中…");
    sc = 0xFDCB60;
  } else if (voiceText[0] && millis() - voiceTextAt < 8000) {
    snprintf(b, sizeof(b), "识别完成");
    sc = 0x39E75F;
  } else {
    snprintf(b, sizeof(b), "按住A说话");
  }
  cnDrawCenterAt(PW / 2, 96, b, sc, false);

  // 电平条
  M5.Lcd.drawRect(20, 112, 95, 8, 0x2A2A32);
  if (voiceRec) {
    int lvl = voiceLevel;
    if (lvl > 28) lvl = 28;
    M5.Lcd.fillRect(22, 114, lvl * 3, 4, 0xFD20);
  }

  // USB 状态
  cnDrawCenterAt(PW / 2, 128,
                 usbMicOn ? "USB 麦克风已就绪" : "USB 麦克风未就绪",
                 usbMicOn ? 0x39E75F : 0xFD8040, false);

  // 识别卡片
  M5.Lcd.fillRoundRect(8, 146, PW - 16, 50, 6, 0x101018);
  M5.Lcd.drawRoundRect(8, 146, PW - 16, 50, 6, 0x2A2A32);
  cnDraw(14, 149, "识别", 0x7A8698, false);
  if (voiceText[0]) {
    cnDrawWrapped(voiceText, 14, 166, 107, 16, 0xEAF2FF, false);
  } else {
    cnDraw(14, 166, voiceWaiting ? "转写中…" : "等待说话…", 0x556070, false);
  }

  cnDrawCenterAt(PW / 2, 204, "按住A 说话", 0xD8D8D8, false);
  cnDrawCenterAt(PW / 2, 220, usbHidOn ? "B 键粘贴 (Cmd+V)" : "B 键复制粘贴",
                 usbHidOn ? 0x9AA3B2 : 0x556070, false);
}

static void voiceEnter() {
  app = APP_MIC;
  if (!M5.Mic.isRunning()) {
    M5.Mic.setBufferReleaseCallback(nullptr, micReleaseCb);
    M5.Mic.begin();
  }
  voiceWarmUntil = millis() + 900;
  voiceRec = false;
  voiceWaiting = false;
  voiceText[0] = 0;
  drawMicApp();
  Serial.printf("[dice] mic usb=%d hid=%d\n", usbMicOn ? 1 : 0, usbHidOn ? 1 : 0);
}

static void voiceStart() {
  if (voiceRec || millis() < voiceWarmUntil) return;
  if (!micBuf) {
    micBuf = (int16_t*)heap_caps_malloc(MIC_MAX * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!micBuf) micBuf = (int16_t*)malloc(MIC_MAX * 2);
    if (!micBuf) return;
  }
  micDone = 0;
  micActive = true;
  bool ok = M5.Mic.record(micBuf, MIC_CHUNK, 16000);
  if (ok) ok = M5.Mic.record(micBuf + MIC_CHUNK, MIC_CHUNK, 16000);
  if (!ok) { micActive = false; return; }
  voiceRec = true;
  voiceWaiting = false;
  voiceText[0] = 0;
  voicePushed = 0;
  memset(wave, 0, sizeof(wave));
  waveIdx = 0;
  voiceStartMs = millis();
  voiceLastDraw = 0;
  if (soundOn) M5.Speaker.tone(1200, 30);
  drawMicApp();
}

static void voiceStop() {
  if (!voiceRec) return;
  micActive = false;
  voiceRec = false;
  size_t n = micDone;
  voiceWaiting = true;
  if (soundOn) M5.Speaker.tone(800, 40);
  if (n > 1600) {
    Serial.printf("[voice] audio %u %u\n", (unsigned)n, 16000);
    Serial.write((const uint8_t*)micBuf, n * 2);
    Serial.flush();
  }
  drawMicApp();
}

static void voiceSelfTest() {
  if (!M5.Mic.isRunning()) {
    M5.Mic.setBufferReleaseCallback(nullptr, micReleaseCb);
    M5.Mic.begin();
    delay(900);
  }
  static int16_t tmp[8000];
  if (!M5.Mic.record(tmp, 8000, 16000)) {
    Serial.println("[voice] selftest samples=0");
    return;
  }
  uint32_t t0 = millis();
  while (M5.Mic.isRecording() && millis() - t0 < 1500) delay(10);
  bool done = !M5.Mic.isRecording();
  uint32_t rms = 0;
  for (int i = 0; i < 8000; i += 8) rms += abs(tmp[i]);
  rms /= 1000;
  if (M5.Mic.isRunning()) M5.Mic.end();
  Serial.printf("[voice] selftest samples=%d rms=%u\n", done ? 8000 : 0, (unsigned)rms);
}

// HID 键盘：Cmd+V 粘贴
static void hidPaste() {
  if (!usbHidOn) { Serial.println("[dice] hid off"); return; }
  usbKb.press(KEY_LEFT_GUI);
  delay(12);
  usbKb.press('v');
  delay(18);
  usbKb.releaseAll();
  if (soundOn) M5.Speaker.tone(1800, 25);
  Serial.println("[dice] hid paste");
}


static void drawApp() {
  if (settingsOpen) { drawSettings(); return; }
  switch (app) {
    case APP_MENU:  drawMenu(); break;
    case APP_DICE:  drawAll(); break;
    case APP_TOOLS: drawTools(); break;
    case APP_MBTI: drawMbti(); break;
    case APP_NFC:  drawNfc(); break;
    case APP_MIC:  drawMicApp(); break;
  }
}

static void enterApp(uint8_t idx) {
  App target = (App)MENU_APPS[idx % 5];
  if (target == APP_DICE) {
    app = APP_DICE;
    drawAll();
  } else if (target == APP_TOOLS) {
    app = APP_TOOLS;
    toolEnter();
  } else if (target == APP_MBTI) {
    mbtiEnter();
  } else if (target == APP_NFC) {
    nfcEnter();
  } else {
    voiceEnter();
  }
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
                "hist=%d app=%d menu=%d tool=%d bpm=%d sw=%lu sk=%d mbti=%s sips=[",
                (int)mode, playerCount, curPlayer, volumePct, soundOn ? 1 : 0,
                voiceOn ? 1 : 0, boardPage, histCount, (int)app, menuSel,
                (int)tool, bpm, (unsigned long)swElapsed(), (int)settingsKind, mbtiCode);
  for (int i = 0; i < playerCount; ++i)
    Serial.printf("%d%s", sips[i], i + 1 < playerCount ? "," : "");
  Serial.println("]");
}

static void handleSerial() {
  if (!Serial.available()) return;

  // 主机下行指令（行协议）：[time]/[host]/[ack]/[text]
  if (Serial.peek() == '[') {
    char line[104];
    int n = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 300 && n < (int)sizeof(line) - 1) {
      if (!Serial.available()) { delay(5); continue; }
      int ch = Serial.read();
      if (ch == '\n') break;
      if (ch != '\r') line[n++] = (char)ch;
    }
    line[n] = 0;
    if (strncmp(line, "[time]", 6) == 0) {
      int hh = 0, mm = 0;
      if (sscanf(line + 6, " %d:%d", &hh, &mm) == 2 && hh >= 0 && hh < 24 && mm >= 0 && mm < 60) {
        clockBaseMin = hh * 60 + mm;
        clockBaseMs = millis();
        clockSyncedByHost = true;
        if (app == APP_MENU && !settingsOpen) drawMenu();
        Serial.printf("[dice] time=%02d:%02d\n", hh, mm);
      } else {
        Serial.println("[dice] time=err");
      }
      return;
    }
    if (strncmp(line, "[host]", 6) == 0 || strncmp(line, "[ack]", 5) == 0) {
      hostSeenMs = millis();
      if (strncmp(line, "[ack]", 5) == 0) voiceWaiting = true;
      if (app == APP_MIC) drawMicApp();
      if (strncmp(line, "[host]", 6) == 0) Serial.println("[voice] hello");
      return;
    }
    if (strncmp(line, "[text]", 6) == 0) {
      const char* t = line + 6;
      while (*t == ' ') ++t;
      strncpy(voiceText, t, sizeof(voiceText) - 1);
      voiceText[sizeof(voiceText) - 1] = 0;
      voiceTextAt = millis();
      voiceWaiting = false;
      hostSeenMs = millis();
      if (app == APP_MIC) drawMicApp();
      Serial.println("[voice] text ok");
    }
    return;
  }

  int c = Serial.read();
  if (c == 'C') { receiveCards(); return; }

  if (c == 'I') {
    Serial.printf("[dice] boot ok v4.0 board=%d players=%d cur=%d vol=%d snd=%d vc=%d\n",
                  (int)M5.getBoard(), playerCount, curPlayer, volumePct,
                  soundOn ? 1 : 0, voiceOn ? 1 : 0);
    Serial.printf("[dice] spiffs=%d cards=%d/%d\n", fsOk ? 1 : 0, nTruth, nDare);
    return;
  }
  if (c == 'Y') { mbtiReset(); mbtiEnter(); Serial.println("[dice] mbti start"); return; }
  if (c == 'y') { mbtiAnswer(0); return; }
  if (c == 'x') { mbtiAnswer(1); return; }
  if (c == 'N') { nfcEnter(); return; }
  if (c == 'M') { voiceEnter(); return; }
  if (c == 'h') { hidPaste(); return; }
  if (c == 'Z') { Serial.println("[dice] reboot"); delay(60); ESP.restart(); }
  if (c == 'D') {
    Serial.println("[dice] download mode");
    delay(120);
    REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
    esp_restart();
  }

  if (c == 'r' && app == APP_DICE && mode != M_BOARD && !rolling && !settingsOpen) {
    doRoll();
  } else if (c == 'b' && !rolling) {
    if (settingsOpen) {
      settingsOpen = false;
      app = settingsReturn;
      drawApp();
    } else if (app == APP_MENU) {
      menuSel = (menuSel + 1) % 5;
      drawMenu();
      Serial.printf("[dice] menu=%d\n", menuSel);
    } else if (app == APP_DICE) {
      nextMode();
    } else if (app == APP_TOOLS) {
      tool = (Tool)((tool + 1) % T_COUNT);
      toolEnter();
      Serial.printf("[dice] tool=%d\n", (int)tool);
    } else if (app == APP_MBTI) {
      mbtiAnswer(1);
    } else if (app == APP_NFC) {
      nfcHasCard = false;
      nfcText[0] = 0;
      snprintf(nfcMsg, sizeof(nfcMsg), "已清除");
      nfcMsgColor = 0x7A8698;
      drawNfc();
    } else if (app == APP_MIC) {
      hidPaste();
    } else {
      App prev = app;
      app = APP_MENU;
      menuSel = menuPos(prev);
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
    menuSel = (menuSel + 1) % 5;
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
  } else if (c == 'V') {
    voiceSelfTest();
  } else if (c == 'a' && !rolling) {
    // 调试：录 1.5s 并发送 WAV(PCM)
    if (!M5.Mic.isRunning()) {
      M5.Mic.setBufferReleaseCallback(nullptr, micReleaseCb);
      M5.Mic.begin();
      delay(900);
    }
    if (!micBuf) {
      micBuf = (int16_t*)heap_caps_malloc(MIC_MAX * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (!micBuf) micBuf = (int16_t*)malloc(MIC_MAX * 2);
    }
    if (micBuf && M5.Mic.record(micBuf, MIC_CHUNK, 16000)
        && M5.Mic.record(micBuf + MIC_CHUNK, MIC_CHUNK, 16000)) {
      micActive = true;
      micDone = 0;
      uint32_t t0 = millis();
      while (millis() - t0 < 1500) delay(10);
      micActive = false;
      size_t n = micDone;
      Serial.printf("[voice] audio %u 16000\n", (unsigned)n);
      Serial.write((const uint8_t*)micBuf, n * 2);
      Serial.flush();
    }
  } else if (c == 'i') {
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
  usbMicOn = usbMic.begin();
  usbKb.begin();
  usbHidOn = true;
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

  Serial.printf("[dice] boot ok v4.0 board=%d players=%d cur=%d vol=%d snd=%d vc=%d\n",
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

  {
    const char* bt = __TIME__;   // "HH:MM:SS"
    clockH = (bt[0] - '0') * 10 + (bt[1] - '0');
    clockM = (bt[3] - '0') * 10 + (bt[4] - '0');
    clockBaseMin = clockH * 60 + clockM;
    clockBaseMs = millis();
  }
  app = APP_MENU;
  menuSel = 0;
  drawMenu();
  inputLockUntil = millis() + 1200;
}

void loop() {
  M5.update();
  handleSerial();

  static App prevApp = APP_MENU;
  if (prevApp == APP_MIC && app != APP_MIC) voiceExit();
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
        menuSel = menuPos(prev);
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
          menuSel = (menuSel + 1) % 5;
          sfxClick();
          drawMenu();
        } else if (app == APP_DICE) {
          if (!comboUsed) nextMode();
        } else if (app == APP_TOOLS) {
          tool = (Tool)((tool + 1) % T_COUNT);
          sfxClick();
          toolEnter();
        } else if (app == APP_MBTI) {
          mbtiAnswer(1);
        } else if (app == APP_NFC) {
          nfcHasCard = false;
          nfcText[0] = 0;
          snprintf(nfcMsg, sizeof(nfcMsg), "已清除");
          nfcMsgColor = 0x7A8698;
          drawNfc();
        } else if (app == APP_MIC) {
          hidPaste();
        } else {
          App prev = app;
          app = APP_MENU;
          menuSel = menuPos(prev);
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

  // 语音棒：电平 + 推流到 USB 麦克风
  if (!rolling && app == APP_MIC && voiceRec) {
    updateWave();
    if (usbMicOn && micDone > voicePushed) {
      size_t n = micDone - voicePushed;
      if (n > 1600) n = 1600;
      usbMic.write(micBuf + voicePushed, (uint16_t)(n * 2));
      voicePushed += n;
    }
    if (millis() - voiceLastDraw > 80) {
      voiceLastDraw = millis();
      drawMicApp();
    }
    if (millis() - voiceStartMs > 7900) voiceStop();
  }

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
    } else if (app == APP_MBTI) {
      if (M5.BtnA.wasPressed()) mbtiAnswer(0);
    } else if (app == APP_NFC) {
      if (M5.BtnA.pressedFor(700) && !aLongUsed) {
        aLongUsed = true;
        if (!nfcReady) {
          nfcReady = nfcProbe();
          snprintf(nfcMsg, sizeof(nfcMsg), nfcReady ? "模块就绪" : "无模块");
          nfcMsgColor = nfcReady ? 0x39E75F : 0xFD8040;
        } else if (nfcReadCard()) {
          nfcReadText();
          bool w = nfcWriteText();
          snprintf(nfcMsg, sizeof(nfcMsg), w ? "写入成功" : "写入失败");
          nfcMsgColor = w ? 0x39E75F : 0xFD8040;
        } else {
          snprintf(nfcMsg, sizeof(nfcMsg), "没有卡片");
          nfcMsgColor = 0xFD8040;
        }
        sfxClick();
        drawNfc();
      } else if (M5.BtnA.wasReleased() && !aLongUsed) {
        if (!nfcReady) {
          nfcReady = nfcProbe();
          snprintf(nfcMsg, sizeof(nfcMsg), nfcReady ? "模块就绪" : "无模块");
          nfcMsgColor = nfcReady ? 0x39E75F : 0xFD8040;
        } else if (nfcReadCard()) {
          nfcReadText();
          snprintf(nfcMsg, sizeof(nfcMsg), nfcText[0] ? "已读卡片" : "已读 UID");
          nfcMsgColor = 0x39E75F;
        } else {
          snprintf(nfcMsg, sizeof(nfcMsg), "没有卡片");
          nfcMsgColor = 0xFD8040;
        }
        sfxClick();
        drawNfc();
      }
    } else if (app == APP_MIC) {
      if (M5.BtnA.wasPressed()) voiceStart();
      if (M5.BtnA.wasReleased()) voiceStop();
    }
  }

  if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) comboUsed = false;
  if (!M5.BtnA.isPressed()) aLongUsed = false;

  delay(10);
}
