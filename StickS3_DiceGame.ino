/*
 * ─────────────────────────────────────────────────────────────
 *  StickS3 骰子喝酒 · v3.14
 * ─────────────────────────────────────────────────────────────
 *
 *  硬件 : M5Stack StickS3 (K150)
 *         ESP32-S3 / ST7789P3 135x240 / BMI270 IMU
 *         KEY1=G11(BtnA) / KEY2=G12(BtnB) / ES8311 扬声器
 *
 *  玩法 :
 *    · 摇骰喝酒  摇一摇或按A掷两颗骰，按规则喝酒，轮流坐庄
 *    · 比大小    当前玩家 vs 下一位玩家，输家喝一口
 *    · 大冒险    随机抽真心话 / 大冒险卡（题库可外置到 SPIFFS）
 *    · 记分板    全员排行 + 近16轮喝酒走势图
 *    · A+B 组合键 跳过当前玩家
 *    · B键短按  切换模式 / B键长按 设置（人数、音量、音效、播报）
 *
 *  v3.14 新增 :
 *    · 语音播报：预录中文片段拼接（玩家/口数/酒种/特殊结果），离线即时
 *    · 设置页增加「播报」开关，音量统一控制，掉电保存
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
enum App : uint8_t { APP_MENU = 0, APP_DICE, APP_TOOLS, APP_PLANE, APP_VOICE, APP_COUNT };
static const char* APP_ENTRY[4] = { "骰子喝酒", "工具包", "飞机大战", "语音输入" };

// 工具包子工具
enum Tool : uint8_t { T_SW = 0, T_LEVEL, T_METRO, T_COUNT };
static const char* TOOL_NAME[T_COUNT] = { "秒表", "水平仪", "节拍器" };

// 设置上下文：骰子设置 / 飞机设置
enum SettingsKind : uint8_t { SK_DICE = 0, SK_PLANE };
static const char* DIFF_NAME[3] = { "简单", "普通", "困难" };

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
uint8_t planeDiff = 1;      // 0 简单 / 1 普通 / 2 困难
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

// 飞机大战
uint16_t planeHi = 0;
bool planeQuit = false;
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
  prefs.putUShort("phi", planeHi);
  prefs.putUChar("pd", planeDiff);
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
  planeHi = prefs.getUShort("phi", 0);
  planeDiff = prefs.getUChar("pd", 1);
  if (planeDiff > 2) planeDiff = 1;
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
          M5.Lcd.writePixel(x + col, y + row, color);
      }
    }
  }
  return w;
}

static void cnDraw(int x, int y, const char* s, uint16_t color, bool big) {
  const uint8_t* p = (const uint8_t*)s;
  int cx = x;
  M5.Lcd.startWrite();
  while (*p) {
    uint32_t cp;
    int n = utf8Decode(p, &cp);
    cx += drawGlyph(cx, y, cp, color, big);
    p += n;
  }
  M5.Lcd.endWrite();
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
  M5.Lcd.startWrite();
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
  M5.Lcd.endWrite();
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
  cnDrawRight(124, 8, settingsKind == SK_PLANE ? "飞机" : "骰子", 0x6A7280, false);

  bool plane = (settingsKind == SK_PLANE);
  const char* labels[4];
  char vals[4][12];
  if (plane) {
    labels[0] = "难度";
    labels[1] = "音量";
    labels[2] = "音效";
    labels[3] = "播报";
    snprintf(vals[0], sizeof(vals[0]), "%s", DIFF_NAME[planeDiff]);
    snprintf(vals[1], sizeof(vals[1]), "%d%%", volumePct);
    snprintf(vals[2], sizeof(vals[2]), "%s", soundOn ? "开" : "关");
    snprintf(vals[3], sizeof(vals[3]), "%s", voiceOn ? "开" : "关");
  } else {
    labels[0] = "玩家人数";
    labels[1] = "音量";
    labels[2] = "音效";
    labels[3] = "播报";
    snprintf(vals[0], sizeof(vals[0]), "%d人", playerCount);
    snprintf(vals[1], sizeof(vals[1]), "%d%%", volumePct);
    snprintf(vals[2], sizeof(vals[2]), "%s", soundOn ? "开" : "关");
    snprintf(vals[3], sizeof(vals[3]), "%s", voiceOn ? "开" : "关");
  }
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
  if (settingsKind == SK_PLANE) {
    if (settingsItem == 0) {
      planeDiff = (planeDiff + 1) % 3;
    } else if (settingsItem == 1) {
      volumePct = (volumePct >= 100) ? 0 : volumePct + 20;
      applyVolume();
    } else if (settingsItem == 2) {
      soundOn = !soundOn;
    } else {
      voiceOn = !voiceOn;
      if (!voiceOn) M5.Speaker.stop();
    }
  } else {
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
  }
  saveState();
  sfxClick();
  drawSettings();
  Serial.printf("[dice] set sk=%d item=%d players=%d vol=%d snd=%d vc=%d diff=%d\n",
                (int)settingsKind, settingsItem, playerCount, volumePct,
                soundOn ? 1 : 0, voiceOn ? 1 : 0, planeDiff);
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
static const uint8_t MENU_APPS[4] = { APP_DICE, APP_PLANE, APP_VOICE, APP_TOOLS };
static const char* MENU_NAMES[4] = { "骰子喝酒", "飞机大战", "语音输入", "工具包" };

static uint8_t menuPos(App a) {
  for (int i = 0; i < 4; ++i) if (MENU_APPS[i] == a) return i;
  return 0;
}

static void drawMenuIconLine(int i, int x, int y, uint16_t c) {
  if (i == 0) {              // 骰子线框
    M5.Lcd.drawRoundRect(x, y, 18, 18, 4, c);
    M5.Lcd.fillCircle(x + 6, y + 6, 2, c);
    M5.Lcd.fillCircle(x + 12, y + 12, 2, c);
  } else if (i == 1) {       // 飞机线框
    M5.Lcd.drawTriangle(x + 9, y, x + 1, y + 18, x + 17, y + 18, c);
    M5.Lcd.drawFastVLine(x + 9, y + 3, 13, c);
  } else if (i == 2) {       // 麦克风线框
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

  for (int i = 0; i < 4; ++i) {
    int y = 42 + i * 44;
    bool sel = (i == menuSel);
    M5.Lcd.fillRect(0, y, PW, 40, 0x0000);
    if (sel) {
      M5.Lcd.fillRect(6, y, PW - 12, 40, 0x18E3);
      M5.Lcd.fillRect(6, y, 3, 40, 0xFD20);
    }
    uint16_t ic = sel ? 0xFD20 : 0x9CF3;
    uint16_t tc = sel ? 0xFFFFFF : 0xC8C8C8;
    drawMenuIconLine(i, 20, y + 10, ic);
    cnDraw(48, y + 11, MENU_NAMES[i], tc, false);
    if (sel) cnDrawRight(122, y + 11, ">", 0xFD20, false);
    M5.Lcd.drawFastHLine(0, y + 41, PW, 0x2124);
  }
  cnDrawCenterAt(PW / 2, 220, "B换项  A进入", 0x8410, false);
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

/* ═════════════ 飞机大战 v3（竖屏体感 · 暂停/BOSS） ═════════════ */
static const int PLAY_Y = 206;

struct PBullet { float x, y; bool on; };
struct EBullet { float x, y, vx; bool on; };
struct PEnemy { float x, y, vy; uint8_t hp, type; uint32_t nextShot; bool on; };
struct PPick { float x, y; uint8_t kind; bool on; };
struct PStar { uint8_t x, y, spd; };
struct PBoss { float x, dir; int16_t hp, maxhp; uint32_t nextShot; uint8_t pattern; bool on; };
struct PParticle { float x, y, vx, vy; uint8_t life; uint16_t color; };
struct PFloat { float x, y; uint8_t life; uint16_t color; char txt[10]; };

static PBullet pbul[10];
static EBullet ebul[12];
static PEnemy pen[6];
static PPick pickups[3];
static PStar stars[24];
static PBoss boss;
static PParticle parts[26];
static PFloat pfloats[6];
static uint32_t planeStartMs;
static uint8_t weaponLv;
static uint16_t nextWeaponScore;
static bool bossWarn;
static uint32_t bossWarnUntil;
static uint32_t hitFlashUntil;
static uint32_t goldFlashUntil;
static bool wingsOn;
static uint32_t lastWingShot;
static uint32_t bombWaveUntil;
static float bombWaveX;
static uint16_t waveNo;
static uint32_t waveAt;
static bool lastNewHi;

static float planeX = PW / 2;
static float tiltBase = 0;
static float tiltDir = 1;
static float tiltSmooth = 0;
static uint8_t planeLives, planeBombs;
static uint16_t planeScore, planeCombo;
static uint32_t lastShotMs, lastSpawnMs, invUntil, shieldUntil, powerUntil;
static uint32_t comboAt, bombAt;
static uint16_t nextBossScore;
static uint8_t bossCount;
static bool planePaused;
static bool planeRestart;

static void starsInit() {
  for (auto& s : stars) {
    s.x = random(0, PW);
    s.y = random(20, PH);
    s.spd = random(1, 3);
  }
}

static void planeInit() {
  planeX = PW / 2;
  planeLives = 3;
  planeBombs = 2;
  planeScore = 0;
  planeCombo = 0;
  tiltSmooth = 0;
  for (auto& b : pbul) b.on = false;
  for (auto& b : ebul) b.on = false;
  for (auto& e : pen) e.on = false;
  for (auto& p : pickups) p.on = false;
  boss.on = false;
  bossCount = 0;
  nextBossScore = 70;
  weaponLv = 1;
  nextWeaponScore = 40;
  bossWarn = false;
  bossWarnUntil = 0;
  hitFlashUntil = 0;
  goldFlashUntil = 0;
  wingsOn = false;
  lastWingShot = 0;
  bombWaveUntil = 0;
  bombWaveX = 120;
  waveNo = 0;
  waveAt = 0;
  for (auto& pt : parts) pt.life = 0;
  for (auto& f : pfloats) f.life = 0;
  planeStartMs = millis();
  planePaused = false;
  starsInit();
  lastShotMs = lastSpawnMs = millis();
  invUntil = shieldUntil = powerUntil = 0;
  comboAt = bombAt = 0;
}

// 竖屏校准：水平基准 + 向右倾斜方向（自动适配握持方向）
static void planeCalibrate() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x05070B);
  M5.Lcd.fillGradientRect(0, 0, PW, 26, 0x1E2836, 0x070A0F,
                          lgfx::v1::fill_style_t::vertical_linear);
  cnDraw(6, 4, "倾斜校准", 0xEAF2FF, true);

  int cx = PW / 2, top = 38;
  M5.Lcd.fillTriangle(cx, top, cx - 16, top + 26, cx + 16, top + 26, 0x2E9FD8);
  M5.Lcd.fillRect(cx - 2, top + 4, 4, 30, 0x5FD0FF);
  M5.Lcd.fillCircle(cx, top + 12, 3, 0x07FF);
  M5.Lcd.fillRect(cx - 1, top + 34, 2, 4, 0xFD8040);

  cnDrawCenterAt(PW / 2, 104, "保持水平", C_GOLD, true);
  cnDrawCenterAt(PW / 2, 136, "把设备放平", 0x9AA6B8, false);
  M5.Lcd.drawRect(24, 168, 87, 10, 0x3A4A60);
  M5.Lcd.fillRect(26, 170, 83, 6, 0x0C141C);

  float sum = 0;
  int n = 0;
  uint32_t t0 = millis();
  while (true) {
    uint32_t t = millis() - t0;
    if (t >= 700) break;
    M5.update();
    if (Serial.available() && Serial.read() == 'q') { planeQuit = true; return; }
    float ax, ay, az;
    if (M5.Imu.getAccel(&ax, &ay, &az)) { sum += ay; ++n; }
    M5.Lcd.fillRect(26, 170, (int)(83 * t / 700), 6, C_GOLD);
    delay(20);
  }
  tiltBase = n ? sum / n : 0;

  M5.Lcd.fillRect(0, 96, PW, 80, 0x05070B);
  cnDrawCenterAt(PW / 2, 104, "向右倾斜", C_GOLD, true);
  cnDrawCenterAt(PW / 2, 136, "保持 1 秒", 0x9AA6B8, false);
  M5.Lcd.drawRect(24, 168, 87, 10, 0x3A4A60);
  M5.Lcd.fillRect(26, 170, 83, 6, 0x0C141C);

  sum = 0;
  n = 0;
  t0 = millis();
  while (true) {
    uint32_t t = millis() - t0;
    if (t >= 1100) break;
    M5.update();
    if (Serial.available() && Serial.read() == 'q') { planeQuit = true; return; }
    float ax, ay, az;
    if (M5.Imu.getAccel(&ax, &ay, &az)) { sum += ay; ++n; }
    M5.Lcd.fillRect(26, 170, (int)(83 * t / 1100), 6, C_GOLD);
    delay(20);
  }
  float d = (n ? sum / n : 0) - tiltBase;
  tiltDir = (d < 0 && fabsf(d) >= 0.04f) ? -1.0f : 1.0f;
}


static void spawnFloat(float x, float y, uint16_t c, const char* t) {
  for (auto& f : pfloats) if (f.life == 0) {
    f.x = x;
    f.y = y;
    f.life = 18;
    f.color = c;
    strncpy(f.txt, t, sizeof(f.txt) - 1);
    f.txt[sizeof(f.txt) - 1] = 0;
    break;
  }
}

static void spawnBurst(float x, float y, uint16_t c, uint8_t n) {
  for (int i = 0; i < n; ++i)
    for (auto& p : parts) if (p.life == 0) {
      p.x = x;
      p.y = y;
      p.vx = random(-120, 121) / 100.0f;
      p.vy = random(-140, 41) / 100.0f;
      p.life = 12 + random(0, 10);
      p.color = c;
      break;
    }
}

// 战机位图（25x28, bit0=最左）
static const uint32_t PLANE_BMP[28] = {
  0x0001000, 0x0003800, 0x0003800, 0x0003800, 0x0007C00, 0x0007C00,
  0x0007C00, 0x0007C00, 0x000FE00, 0x000FE00, 0x001FF00, 0x001FF00,
  0x1FFFFFF, 0x1FFFFFF, 0x1FFFFFF, 0x0FFFFFE, 0x07FFFFC, 0x000FE00,
  0x000FE00, 0x000FE00, 0x000FE00, 0x001FF00, 0x00FFFE0, 0x00FFFE0,
  0x01FFFF0, 0x000FE00, 0x000C600, 0x000C600
};
static const int PLANE_W = 25;
static const int PLANE_H = 28;
static const int PLANE_CY = 198;

static void drawPlaneSprite(uint32_t now) {
  int x0 = (int)planeX - 12;
  int y0 = PLAY_Y - 22;
  bool inv = (now < invUntil);
  uint16_t body = (inv && ((now / 100) & 1)) ? 0x7BEF : C_CYAN;

  M5.Lcd.startWrite();
  for (int row = 0; row < PLANE_H; ++row) {
    uint32_t m = PLANE_BMP[row];
    int col = 0;
    while (col < PLANE_W) {
      if (m & (1u << col)) {
        int s = col;
        while (col < PLANE_W && (m & (1u << col))) ++col;
        M5.Lcd.fillRect(x0 + s, y0 + row, col - s, 1, body);
      } else {
        ++col;
      }
    }
  }
  M5.Lcd.fillRect(x0 + 11, y0 + 6, 3, 4, 0x07FF);   // 座舱
  int fl = 4 + (int)((now / 40) % 6);
  M5.Lcd.fillTriangle(x0 + 9, y0 + 27, x0 + 11, y0 + 27, x0 + 10, y0 + 27 + fl, 0xFC60);
  M5.Lcd.fillTriangle(x0 + 14, y0 + 27, x0 + 16, y0 + 27, x0 + 15, y0 + 27 + fl, 0xFC60);
  M5.Lcd.endWrite();
  if (now < shieldUntil)
    M5.Lcd.drawCircle((int)planeX, PLANE_CY, 18, C_GREEN);

  // 僚机
  if (wingsOn) {
    for (int s = -1; s <= 1; s += 2) {
      int wx = (int)planeX + s * 18;
      int wy = PLAY_Y + 2;
      M5.Lcd.fillTriangle(wx, wy + 4, wx - 4, wy, wx + 4, wy, 0x9FE8FF);
      M5.Lcd.fillRect(wx - 1, wy - 3, 2, 4, 0x5FD0FF);
    }
  }

  // 炸弹冲击波
  if (now < bombWaveUntil) {
    float pr = 1.0f - (bombWaveUntil - now) / 420.0f;
    int r = (int)(pr * 90);
    M5.Lcd.drawCircle((int)bombWaveX, PLANE_CY, r, 0xFD20);
    if (r > 8) M5.Lcd.drawCircle((int)bombWaveX, PLANE_CY, r - 8, 0xFFE080);
  }

  // 波次横幅
  if (waveAt && now - waveAt < 1200) {
    char wb[16];
    snprintf(wb, sizeof(wb), "第 %u 波", waveNo);
    cnDrawCenterAt(PW / 2, 66, wb, C_GOLD, true);
  }
}

static void drawPlaneFrame(uint32_t now) {
  M5.Lcd.fillRect(0, 0, PW, PH, C_BG);

  for (auto& s : stars) {
    M5.Lcd.drawPixel(s.x, s.y, (s.spd == 1) ? 0x39E7 : 0x6B4D);
    s.y += s.spd;
    if (s.y > PH) { s.y = 20; s.x = random(0, PW); s.spd = random(1, 3); }
  }

  // HUD
  M5.Lcd.fillGradientRect(0, 0, PW, 20, 0x1E2836, 0x070A0F,
                          lgfx::v1::fill_style_t::vertical_linear);
  M5.Lcd.drawFastHLine(0, 19, PW, 0x3A4A60);
  char b[24];
  snprintf(b, sizeof(b), "分数 %u", planeScore);
  cnDrawEmb(4, 2, b, 0xEAF2FF, 0x000000, false);
  snprintf(b, sizeof(b), "W%u", (unsigned)(planeScore / 40 + 1));
  cnDrawRightEmb(96, 2, b, 0xFFD98A, 0x000000, false);
  for (int i = 0; i < planeLives; ++i) {
    int x = 104 + i * 10;
    M5.Lcd.fillTriangle(x, 6, x + 7, 10, x, 14, 0x5FE0FF);
  }

  // 连击徽章 / BOSS 血条
  if (boss.on) {
    M5.Lcd.fillRect(10, 22, PW - 20, 6, 0x2A0A0A);
    M5.Lcd.drawRect(10, 22, PW - 20, 6, 0x5A1A1A);
    int w = (PW - 24) * boss.hp / boss.maxhp;
    if (w < 0) w = 0;
    M5.Lcd.fillRect(12, 24, w, 2, 0xF04040);
    for (int t = 1; t < 4; ++t)
      M5.Lcd.drawFastVLine(12 + (PW - 24) * t / 4, 23, 4, 0x5A1A1A);
  } else if (planeCombo >= 2 && now - comboAt < 2500) {
    snprintf(b, sizeof(b), "连击 %u", planeCombo);
    int w = cnTextWidth(b, false) + 10;
    M5.Lcd.fillRoundRect(PW / 2 - w / 2, 22, w, 16, 8, 0x2A1E08);
    cnDrawCenterAt(PW / 2, 22, b, C_GOLD, false);
  }

  // 底部：武器/僚机/炸弹/计时条
  snprintf(b, sizeof(b), "Lv%u", weaponLv);
  cnDrawEmb(4, 213, b, 0x7FE8FF, 0x000000, false);
  if (wingsOn) cnDraw(30, 213, "僚机", 0x5FD0FF, false);
  for (int i = 0; i < planeBombs; ++i)
    M5.Lcd.fillCircle(122 - i * 10, 218, 3, 0xFFD98A);
  if (now < shieldUntil) {
    int w = (int)((shieldUntil - now) * 30 / 5000);
    M5.Lcd.fillRect(4, 230, 30, 3, 0x173020);
    M5.Lcd.fillRect(4, 230, w, 3, 0x39E75F);
  }
  if (now < powerUntil) {
    int w = (int)((powerUntil - now) * 30 / 8000);
    M5.Lcd.fillRect(PW - 34, 230, 30, 3, 0x2A1E08);
    M5.Lcd.fillRect(PW - 34, 230, w, 3, 0xFDCB60);
  }

  // 道具
  for (auto& p : pickups) if (p.on) {
    uint16_t c = (p.kind == 0) ? C_CYAN : (p.kind == 1) ? C_GREEN : (p.kind == 2) ? C_GOLD : 0xFC60;
    M5.Lcd.fillRoundRect((int)p.x - 6, (int)p.y - 6, 12, 12, 3, c);
    const char* t = (p.kind == 0) ? "P" : (p.kind == 1) ? "S" : (p.kind == 2) ? "H" : "B";
    int tw = cnTextWidth(t, false);
    cnDraw((int)p.x - tw / 2, (int)p.y - 8, t, C_BG, false);
  }

  for (auto& bl : pbul) if (bl.on)
    M5.Lcd.fillRect((int)bl.x - 1, (int)bl.y, 3, 7, 0xFFE0);
  for (auto& eb : ebul) if (eb.on)
    M5.Lcd.fillRect((int)eb.x - 2, (int)eb.y, 4, 7, 0xF800);

  // 敌机
  for (auto& e : pen) if (e.on) {
    if (e.type == 0) {
      M5.Lcd.fillTriangle((int)e.x, (int)e.y + 9, (int)e.x - 6, (int)e.y,
                          (int)e.x + 6, (int)e.y, C_RED);
    } else if (e.type == 1) {
      M5.Lcd.fillTriangle((int)e.x, (int)e.y + 11, (int)e.x - 9, (int)e.y,
                          (int)e.x + 9, (int)e.y, 0xB81F);
      for (int i = 0; i < e.hp && i < 3; ++i)
        M5.Lcd.fillRect((int)e.x - 5 + i * 5, (int)e.y - 4, 4, 2, C_GOLD);
    } else {   // 冲锋兵
      M5.Lcd.fillTriangle((int)e.x, (int)e.y + 12, (int)e.x - 4, (int)e.y,
                          (int)e.x + 4, (int)e.y, 0xFC60);
    }
  }

  // BOSS
  if (boss.on) {
    int bx = (int)boss.x;
    M5.Lcd.fillRect(bx - 20, 48, 40, 10, 0xB81F);
    M5.Lcd.fillTriangle(bx - 20, 48, bx - 30, 58, bx - 20, 58, 0x8810);
    M5.Lcd.fillTriangle(bx + 20, 48, bx + 30, 58, bx + 20, 58, 0x8810);
    M5.Lcd.fillRect(bx - 26, 58, 52, 5, 0x8810);
    M5.Lcd.fillCircle(bx, 53, 3, C_GOLD);
  }

  // 粒子
  for (auto& p : parts) if (p.life) {
    p.x += p.vx;
    p.y += p.vy;
    p.vy += 0.05f;
    --p.life;
    M5.Lcd.fillRect((int)p.x, (int)p.y, 2, 2, p.color);
  }

  // 飘分
  for (auto& f : pfloats) if (f.life) {
    f.y -= 0.5f;
    --f.life;
    int w = cnTextWidth(f.txt, false);
    cnDraw((int)f.x - w / 2, (int)f.y, f.txt, f.color, false);
  }

  // BOSS 预警
  if (bossWarn && ((now / 140) & 1))
    cnDrawCenterAt(PW / 2, 88, "WARNING", 0xFF4040, true);

  if (boss.on) cnDrawCenterAt(PW / 2, 20, "BOSS", C_GOLD, false);

  // 火力等级
  char lv[8];
  snprintf(lv, sizeof(lv), "Lv%u", weaponLv);
  cnDraw(6, 218, lv, C_CYAN, false);

  drawPlaneSprite(now);

  if (now < hitFlashUntil) M5.Lcd.drawRect(0, 0, PW, PH, 0xFF2020);
  if (now < goldFlashUntil) M5.Lcd.drawRect(0, 0, PW, PH, 0xFD20);
}

static void drawPauseIcon(int kind, int x, int y, uint16_t c) {
  if (kind == 0) {          // 继续
    M5.Lcd.fillTriangle(x, y, x, y + 12, x + 10, y + 6, c);
  } else if (kind == 1) {   // 设置
    M5.Lcd.drawCircle(x + 6, y + 6, 3, c);
    M5.Lcd.fillRect(x + 5, y - 1, 2, 4, c);
    M5.Lcd.fillRect(x + 5, y + 9, 2, 4, c);
    M5.Lcd.fillRect(x - 1, y + 5, 4, 2, c);
    M5.Lcd.fillRect(x + 9, y + 5, 4, 2, c);
  } else if (kind == 2) {   // 重开
    M5.Lcd.drawCircle(x + 6, y + 6, 5, c);
    M5.Lcd.fillTriangle(x + 9, y - 1, x + 14, y + 2, x + 8, y + 3, c);
  } else {                  // 菜单
    M5.Lcd.fillTriangle(x + 6, y - 1, x, y + 6, x + 12, y + 6, c);
    M5.Lcd.fillRect(x + 2, y + 6, 8, 7, c);
  }
}

static void drawPauseOverlay() {
  M5.Lcd.fillRect(0, 0, PW, PH, 0x000000);
  M5.Lcd.fillRoundRect(8, 36, PW - 16, 176, 10, 0x0E141C);
  M5.Lcd.drawRoundRect(8, 36, PW - 16, 176, 10, 0x2A3648);
  cnDrawCenterAt(PW / 2, 46, "已暂停", C_GOLD, true);
  char b[40];
  snprintf(b, sizeof(b), "分数 %u   最高 %u", planeScore, planeHi);
  cnDrawCenterAt(PW / 2, 78, b, 0xE8EDF5, false);
  snprintf(b, sizeof(b), "第 %u 波   生存 %us", (unsigned)(planeScore / 40 + 1),
           (unsigned)((millis() - planeStartMs) / 1000));
  cnDrawCenterAt(PW / 2, 96, b, 0x7A8698, false);
  M5.Lcd.fillRect(16, 112, PW - 32, 1, 0x243244);

  struct Row { uint8_t icon; const char* label; const char* key; };
  static const Row rows[4] = {
    { 0, "继续", "A" },
    { 1, "设置", "长按A" },
    { 2, "重开", "B" },
    { 3, "菜单", "长按B" },
  };
  for (int i = 0; i < 4; ++i) {
    int y = 120 + i * 22;
    drawPauseIcon(rows[i].icon, 20, y + 3, 0x8FD7FF);
    cnDraw(42, y + 2, rows[i].label, 0xE8EDF5, false);
    cnDrawRightEmb(120, y + 2, rows[i].key, 0x7A8698, 0x000000, false);
  }
}


// 暂停中的设置页（A调整 B换项 长按B返回）
static void runSettingsOverlay() {
  settingsOpen = true;
  settingsKind = SK_PLANE;
  settingsItem = 0;
  drawSettings();
  bool bl = false;
  while (true) {
    M5.update();
    if (M5.BtnB.pressedFor(700)) bl = true;
    if (M5.BtnB.wasReleased()) {
      if (bl) break;
      settingsItem = (settingsItem + 1) % 4;
      sfxClick();
      drawSettings();
    }
    if (M5.BtnA.wasPressed()) settingsAdjust();
    delay(10);
  }
  settingsOpen = false;
}

static void drawPlaneOver() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x05070B);
  M5.Lcd.fillGradientRect(0, 0, PW, 26, 0x1E2836, 0x070A0F,
                          lgfx::v1::fill_style_t::vertical_linear);
  cnDraw(6, 4, "飞机大战", 0xEAF2FF, true);

  M5.Lcd.fillRoundRect(8, 34, PW - 16, 160, 10, 0x0E141C);
  M5.Lcd.drawRoundRect(8, 34, PW - 16, 160, 10, 0x2A3648);
  cnDrawCenterAt(PW / 2, 44, lastNewHi ? "新纪录!" : "游戏结束",
                 lastNewHi ? C_GOLD : 0xE8EDF5, true);
  cnDrawCenterAt(PW / 2, 78, "本局得分", 0x7A8698, false);
  char b[24];
  snprintf(b, sizeof(b), "%u", planeScore);
  cnDrawCenterAt(PW / 2, 96, b, C_GOLD, true);
  snprintf(b, sizeof(b), "最高 %u", planeHi);
  cnDrawCenterAt(PW / 2, 128, b, 0x9AA6B8, false);
  snprintf(b, sizeof(b), "第 %u 波 · 生存 %us", (unsigned)(planeScore / 40 + 1),
           (unsigned)((millis() - planeStartMs) / 1000));
  cnDrawCenterAt(PW / 2, 146, b, 0x7A8698, false);
  M5.Lcd.fillRect(20, 162, PW - 40, 1, 0x243244);
  cnDrawCenterAt(PW / 2, 170, "按A重开", 0xE8EDF5, false);
  cnDrawCenterAt(PW / 2, 186, "长按B菜单", 0x7A8698, false);
}


static void planeBomb(uint32_t now) {
  if (planeBombs == 0 || now - bombAt < 1200) return;
  bombAt = now;
  bombWaveUntil = now + 420;
  bombWaveX = planeX;
  --planeBombs;
  for (auto& e : pen) if (e.on) {
    planeScore += (e.type ? 3 : 1);
    e.on = false;
  }
  if (boss.on) {
    boss.hp -= 8;
    if (boss.hp <= 0) {
      boss.on = false;
      planeScore += 40;
      ++bossCount;
      nextBossScore = planeScore + 80 + bossCount * 30;
    }
  }
  for (auto& eb : ebul) eb.on = false;
  if (soundOn) {
    M5.Speaker.tone(150, 300);
    delay(120);
    M5.Speaker.tone(90, 300);
  }
  M5.Lcd.drawRect(0, 0, PW, PH, C_GOLD);
}

static void bossSpawn(uint32_t now) {
  boss.on = true;
  boss.x = PW / 2;
  boss.dir = random(2) ? 0.7f : -0.7f;
  boss.maxhp = 14 + bossCount * 8;
  if (planeDiff == 0) boss.maxhp = boss.maxhp * 80 / 100;
  else if (planeDiff == 2) boss.maxhp = boss.maxhp * 130 / 100;
  boss.hp = boss.maxhp;
  boss.nextShot = now + 900;
}

// 返回 true = 重开本局；false = 结束（含退出）
static bool playPlaneRound() {
  planeInit();
  uint32_t bothSince = 0;
  uint32_t pauseBAt = 0;
  uint32_t aPauseAt = 0;
  bool aLongHeld = false;

  while (true) {
    M5.update();
    uint32_t now = millis();

    // 串口: q 退出 / z 暂停切换
    while (Serial.available()) {
      int c = Serial.read();
      if (c == 'q') { planeQuit = true; return false; }
      if (c == 'z') {
        planePaused = !planePaused;
        Serial.printf("[dice] pause=%d\n", planePaused ? 1 : 0);
        if (planePaused) drawPauseOverlay();
        else drawPlaneFrame(now);
      }
    }

    if (planePaused) {
      if (M5.BtnA.wasPressed()) aPauseAt = now;
      if (M5.BtnA.pressedFor(700) && !aLongHeld) {
        aLongHeld = true;
        runSettingsOverlay();
        drawPauseOverlay();
      } else if (aPauseAt && M5.BtnA.wasReleased()) {
        if (!aLongHeld) {
          planePaused = false;
          drawPlaneFrame(now);
        }
        aPauseAt = 0;
        aLongHeld = false;
      }
      if (M5.BtnB.wasPressed()) pauseBAt = now;
      if (M5.BtnB.pressedFor(800)) {
        planeQuit = true;
        bLongUsed = true;          // 防止松手后主循环误开设置
        return false;
      }
      if (pauseBAt && M5.BtnB.wasReleased() && !aLongHeld) {
        planeRestart = true;
        return true;
      }
      delay(20);
      continue;
    }

    if (M5.BtnA.isPressed() && M5.BtnB.isPressed()) {
      if (!bothSince) bothSince = now;
      else if (now - bothSince > 800) {
        planeQuit = true;
        bLongUsed = true;          // 防止松手后主循环误开设置
        return false;
      }
    } else {
      bothSince = 0;
    }

    if (M5.BtnB.wasPressed()) {   // 暂停
      planePaused = true;
      drawPauseOverlay();
      continue;
    }

    // 竖屏体感：左右倾斜对应 IMU Y 轴（低通平滑）
    float ax, ay, az;
    if (M5.Imu.getAccel(&ax, &ay, &az)) {
      float off = (ay - tiltBase) * tiltDir;
      if (off > 0.5f) off = 0.5f;
      if (off < -0.5f) off = -0.5f;
      tiltSmooth = tiltSmooth * 0.75f + off * 0.25f;
    }
    float target = PW / 2 + tiltSmooth * 110.0f;
    planeX += (target - planeX) * 0.25f;
    if (planeX < 14) planeX = 14;
    if (planeX > PW - 14) planeX = PW - 14;

    // 甩动机身 = 炸弹
    float gx, gy, gz;
    if (M5.Imu.getGyro(&gx, &gy, &gz)) {
      float gm = sqrtf(gx * gx + gy * gy + gz * gz);
      if (gm > 280.0f) planeBomb(now);
    }
    if (M5.BtnA.wasPressed()) planeBomb(now);

    // 自动开火（三向火力 8 秒）
    if (now - lastShotMs >= 185) {
      lastShotMs = now;
      float offs[6];
      int n = 0;
      if (weaponLv <= 1) {
        offs[n++] = 0;
      } else if (weaponLv == 2) {
        offs[n++] = -4;
        offs[n++] = 4;
      } else {
        offs[n++] = 0;
        offs[n++] = -8;
        offs[n++] = 8;
      }
      if (now < powerUntil) {
        offs[n++] = -13;
        offs[n++] = 13;
      }
      for (int k = 0; k < n; ++k)
        for (auto& bl : pbul) if (!bl.on) {
          bl.on = true;
          bl.x = planeX + offs[k];
          bl.y = PLAY_Y - 26 + (k >= 3 ? 4 : 0);
          break;
        }
      if (soundOn) M5.Speaker.tone(1900, 8);
    }

    // 僚机：50 分解锁，每 0.3s 双发
    if (planeScore >= 50) wingsOn = true;
    if (wingsOn && now - lastWingShot >= 300) {
      lastWingShot = now;
      for (int s = -1; s <= 1; s += 2)
        for (auto& bl : pbul) if (!bl.on) {
          bl.on = true;
          bl.x = planeX + s * 18;
          bl.y = PLAY_Y - 8;
          break;
        }
    }
    for (auto& bl : pbul) if (bl.on) { bl.y -= 7.5f; if (bl.y < 14) bl.on = false; }

    // BOSS 预警
    if (!boss.on && !bossWarn && planeScore >= nextBossScore) {
      bossWarn = true;
      bossWarnUntil = now + 1100;
      if (soundOn) { M5.Speaker.tone(880, 120); delay(130); M5.Speaker.tone(440, 160); }
    }
    if (bossWarn && now >= bossWarnUntil) {
      bossWarn = false;
      bossSpawn(now);
    }
    if (boss.on) {
      boss.x += boss.dir;
      if (boss.x < 24) { boss.x = 24; boss.dir = fabsf(boss.dir); }
      if (boss.x > PW - 24) { boss.x = PW - 24; boss.dir = -fabsf(boss.dir); }
      if (now > boss.nextShot) {
        boss.nextShot = now + random(800, 1200);
        boss.pattern = (boss.pattern + 1) % 3;
        if (boss.pattern == 0) {          // 五向扇
          for (int k = -2; k <= 2; ++k)
            for (auto& eb : ebul) if (!eb.on) {
              eb.on = true;
              eb.x = boss.x;
              eb.y = 64;
              eb.vx = k * 0.35f;
              break;
            }
        } else if (boss.pattern == 1) {   // 瞄准三连
          float base = (planeX - boss.x) * 0.012f;
          for (int k = -1; k <= 1; ++k)
            for (auto& eb : ebul) if (!eb.on) {
              eb.on = true;
              eb.x = boss.x;
              eb.y = 64;
              eb.vx = base + k * 0.25f;
              break;
            }
        } else {                          // 七向扇
          for (int k = -3; k <= 3; ++k)
            for (auto& eb : ebul) if (!eb.on) {
              eb.on = true;
              eb.x = boss.x;
              eb.y = 64;
              eb.vx = k * 0.22f;
              break;
            }
        }
      }
    }

    uint16_t wn = planeScore / 40 + 1;
    if (wn != waveNo) {
      waveNo = wn;
      waveAt = now;
    }

    // 刷敌机（难度随分数提升）
    uint32_t interval = (planeScore * 10 < 640) ? (900 - planeScore * 10) : 260;
    if (boss.on) interval = interval * 18 / 10;
    interval = interval * (planeDiff == 0 ? 130 : (planeDiff == 2 ? 78 : 100)) / 100;
    if (now - lastSpawnMs >= interval + (uint32_t)random(0, 180)) {
      lastSpawnMs = now;
      for (auto& e : pen) if (!e.on) {
        uint8_t r = random(100);
        if (planeScore >= 20 && r < 20) e.type = 2;          // 冲锋兵
        else if (planeScore >= 8 && r < 55) e.type = 1;      // 精英
        else e.type = 0;
        e.hp = (e.type == 1) ? 3 : 1;
        e.x = random(14, PW - 14);
        e.y = 20;
        float sp = (planeDiff == 0) ? 0.85f : (planeDiff == 2 ? 1.15f : 1.0f);
        e.vy = (random(45, 85) / 100.0f + planeScore * 0.003f + (e.type == 2 ? 0.85f : 0)) * sp;
        e.nextShot = now + random(900, 2200);
        if (random(100) < 16) {
          int xs[2] = { 34, 100 };
          for (int t = 0; t < 2; ++t)
            for (auto& e2 : pen) if (!e2.on) {
              e2.on = true;
              e2.type = 0;
              e2.hp = 1;
              e2.x = xs[t];
              e2.y = 20;
              e2.vy = e.vy;
              e2.nextShot = 0;
              break;
            }
        }
        break;
      }
    }

    // 敌机移动 / 碰撞 / 开火
    for (auto& e : pen) if (e.on) {
      e.y += e.vy;
      if (e.y > PH + 8) { e.on = false; continue; }

      for (auto& bl : pbul) if (bl.on && fabsf(bl.x - e.x) < 10 && fabsf(bl.y - e.y) < 11) {
        bl.on = false;
        if (e.hp > 0) --e.hp;
        if (e.hp > 0) spawnBurst(e.x, e.y, 0xFFFFFF, 2);
        if (e.hp == 0) {
          e.on = false;
          ++planeCombo;
          comboAt = now;
          uint16_t mult = 1 + (planeCombo / 4 > 4 ? 4 : planeCombo / 4);
          planeScore += (e.type ? 3 : 1) * mult;
          if (planeScore >= nextWeaponScore && weaponLv < 3) {
            ++weaponLv;
            nextWeaponScore = planeScore + 40;
            if (soundOn) { M5.Speaker.tone(1568, 40); delay(50); M5.Speaker.tone(2093, 60); }
          }
          spawnBurst(e.x, e.y, (e.type == 1) ? 0xB81F : (e.type == 2 ? 0xFC60 : 0xF800), 6);
          char fb[8];
          snprintf(fb, sizeof(fb), "+%u", (unsigned)((e.type ? 3 : 1) * mult));
          spawnFloat(e.x, e.y - 6, 0xFFD98A, fb);
          if (random(100) < 22) {
            for (auto& p : pickups) if (!p.on) {
              p.on = true;
              p.x = e.x;
              p.y = e.y;
              p.kind = random(4);
              break;
            }
          }
          if (soundOn) M5.Speaker.tone(1250, 20);
        }
        break;
      }
      if (!e.on) continue;

      // 精英开火（分数越高越密）
      if (e.type == 1 && now > e.nextShot && now > 3000) {
        e.nextShot = now + random(1400, 2600);
        int shots = (planeScore >= 25) ? 3 : 1;
        for (int k = 0; k < shots; ++k) {
          for (auto& eb : ebul) if (!eb.on) {
            eb.on = true;
            eb.x = e.x;
            eb.y = e.y + 10;
            eb.vx = (planeScore >= 25) ? (k - 1) * 0.35f : (planeX - e.x) * 0.012f;
            break;
          }
        }
      }

      if (now > invUntil && fabsf(planeX - e.x) < 8 && fabsf((float)PLANE_CY - e.y) < 12) {
        e.on = false;
        if (now < shieldUntil) {
          shieldUntil = 0;
          if (soundOn) M5.Speaker.tone(800, 60);
        } else {
          if (planeLives) --planeLives;
          planeCombo = 0;
          weaponLv = 1;
          nextWeaponScore = planeScore + 40;
          invUntil = now + 1500;
          hitFlashUntil = now + 160;
          spawnBurst(planeX, PLANE_CY, 0x07FF, 10);
          if (soundOn) M5.Speaker.tone(200, 220);
        }
        if (planeLives == 0) break;
      }
    }

    // 玩家子弹命中 BOSS
    if (boss.on) {
      for (auto& bl : pbul) if (bl.on && fabsf(bl.x - boss.x) < 20 && bl.y > 36 && bl.y < 66) {
        bl.on = false;
        if (--boss.hp <= 0) {
          boss.on = false;
          planeScore += 40;
          ++bossCount;
          nextBossScore = planeScore + 80 + bossCount * 30;
          spawnBurst(boss.x, 55, 0xB81F, 14);
          spawnBurst(boss.x, 55, 0xFD20, 8);
          spawnFloat(boss.x, 60, 0xFFD98A, "+40");
          goldFlashUntil = now + 250;
          for (int k = 0; k < 2; ++k)
            for (auto& p : pickups) if (!p.on) {
              p.on = true;
              p.x = boss.x + (k ? 14 : -14);
              p.y = 72;
              p.kind = random(3);
              break;
            }
          if (soundOn) { M5.Speaker.tone(300, 200); delay(210); M5.Speaker.tone(600, 300); }
        } else if (soundOn) {
          M5.Speaker.tone(900, 12);
        }
      }
    }

    // 敌弹移动 / 命中
    for (auto& eb : ebul) if (eb.on) {
      eb.y += 2.8f;
      eb.x += eb.vx;
      if (eb.y > PH + 6 || eb.x < 0 || eb.x > PW) { eb.on = false; continue; }
      if (now > invUntil && fabsf(planeX - eb.x) < 7 && fabsf((float)PLANE_CY - eb.y) < 12) {
        eb.on = false;
        if (now < shieldUntil) {
          shieldUntil = 0;
          if (soundOn) M5.Speaker.tone(800, 60);
        } else {
          if (planeLives) --planeLives;
          planeCombo = 0;
          weaponLv = 1;
          nextWeaponScore = planeScore + 40;
          invUntil = now + 1500;
          hitFlashUntil = now + 160;
          spawnBurst(planeX, PLANE_CY, 0x07FF, 10);
          if (soundOn) M5.Speaker.tone(200, 220);
        }
      }
    }

    // 道具拾取
    for (auto& p : pickups) if (p.on) {
      float mdx = planeX - p.x;
      float mdy = (float)PLANE_CY - p.y;
      if (mdx * mdx + mdy * mdy < 1600) {
        p.x += mdx * 0.12f;
        p.y += mdy * 0.12f;
      } else {
        p.y += 1.2f;
      }
      if (p.y > PH + 8) { p.on = false; continue; }
      if (fabsf(planeX - p.x) < 14 && fabsf((float)PLANE_CY - p.y) < 16) {
        p.on = false;
        if (p.kind == 0) powerUntil = now + 8000;
        else if (p.kind == 1) shieldUntil = now + 5000;
        else if (p.kind == 2) {
          if (planeLives < 3) ++planeLives;
          else planeScore += 5;
        } else {
          if (planeBombs < 3) ++planeBombs;
          else planeScore += 3;
        }
        if (soundOn) { M5.Speaker.tone(1568, 50); delay(60); M5.Speaker.tone(2093, 70); }
      }
    }

    drawPlaneFrame(now);
    if (planeLives == 0) return false;
    delay(22);
  }
}

static void runPlaneGame() {
  planeQuit = false;
  planeCalibrate();
  if (planeQuit) return;
  for (;;) {
    planeRestart = false;
    bool restart = playPlaneRound();
    if (planeQuit) return;
    if (!restart) break;
  }
  lastNewHi = (planeScore > planeHi);
  if (lastNewHi) {
    planeHi = planeScore;
    saveState();
  }
  if (soundOn) {
    M5.Speaker.tone(440, 150); delay(170);
    M5.Speaker.tone(330, 150); delay(170);
    M5.Speaker.tone(220, 260);
  }
  drawPlaneOver();
}

/* ═════════════ 语音输入 ═════════════ */
static const size_t MIC_CHUNK = 8000;       // 0.5s @16kHz
static const size_t MIC_MAX = 16000 * 6;    // 6s
static int16_t* micBuf = nullptr;
static volatile size_t micDone = 0;
static volatile bool micActive = false;
static bool voiceRec = false;
static uint32_t voiceWarmUntil = 0;
static uint32_t voiceStartMs = 0;
static uint32_t voiceSentMs = 0;
static size_t voiceSentSamples = 0;
static uint32_t voiceLastDraw = 0;
static char voiceText[96] = "";
static uint32_t voiceTextAt = 0;
static uint32_t hostSeenMs = 0;
static bool voiceWaiting = false;
static uint8_t wave[48];
static uint8_t waveIdx = 0;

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
  if (h > 24) h = 24;
  wave[waveIdx] = (uint8_t)h;
  waveIdx = (waveIdx + 1) % 48;
}

static void drawVoice() {
  M5.Lcd.setRotation(0);
  M5.Lcd.fillScreen(0x05070B);

  bool hostOn = hostSeenMs && (millis() - hostSeenMs < 5000);
  cnDraw(10, 3, "语音输入", C_TEXT, true);
  M5.Lcd.fillCircle(122, 12, 4, hostOn ? 0x39E75F : 0xFD8040);

  // 录音圆钮
  int cx = PW / 2, cy = 76, R = 30;
  uint16_t ring = voiceRec ? 0xFF4040
                : (voiceWaiting ? 0xFDCB60
                : (voiceText[0] ? 0x39E75F : 0x4FD1FF));
  M5.Lcd.fillCircle(cx, cy, R + 6, 0x0B1118);
  M5.Lcd.drawCircle(cx, cy, R + 4, 0x1C2836);
  if (voiceRec) {
    int pr = R + 8 + (int)(3.0f * sinf(millis() / 120.0f));
    M5.Lcd.drawCircle(cx, cy, pr, 0x5A2020);
  }
  M5.Lcd.fillCircle(cx, cy, R, 0x101820);
  M5.Lcd.drawCircle(cx, cy, R, ring);
  M5.Lcd.drawCircle(cx, cy, R - 1, ring);
  drawMicIcon(cx - 12, cy - 15, ring);

  // 状态
  char b[24];
  if (voiceRec) {
    snprintf(b, sizeof(b), "录音 %.1fs", (millis() - voiceStartMs) / 1000.0f);
    cnDrawCenterAt(PW / 2, 112, b, 0xFF7070, false);
  } else if (millis() < voiceWarmUntil) {
    cnDrawCenterAt(PW / 2, 112, "麦克风预热", 0xB8C2D4, false);
  } else if (voiceWaiting) {
    cnDrawCenterAt(PW / 2, 112, "转写中…", 0xFDCB60, false);
  } else if (voiceText[0] && millis() - voiceTextAt < 8000) {
    cnDrawCenterAt(PW / 2, 112, "识别完成", 0x39E75F, false);
  } else {
    cnDrawCenterAt(PW / 2, 112, "按住A说话", 0xE8EDF5, false);
  }

  // 波形
  for (int i = 0; i < 48; ++i) {
    uint8_t h = wave[(waveIdx + i) % 48];
    int bh = (voiceRec ? (h / 2 + 1) : 1);
    int x = 16 + i * 2;
    M5.Lcd.drawFastVLine(x, 140 - bh, bh * 2, voiceRec ? 0x4FD1FF : 0x1C2836);
  }
  M5.Lcd.drawFastHLine(16, 140, 96, 0x141E2A);

  // 识别卡片
  M5.Lcd.fillRoundRect(8, 152, 119, 52, 6, 0x0E141C);
  M5.Lcd.drawRoundRect(8, 152, 119, 52, 6, 0x243244);
  cnDraw(14, 154, "识别", 0x6A7280, false);
  if (voiceText[0]) {
    cnDrawWrapped(voiceText, 14, 172, 107, 16, 0xEAF2FF, false);
  } else {
    cnDraw(14, 172, voiceWaiting ? "转写中…" : "等待说话…", 0x556070, false);
  }

  cnDrawCenterAt(PW / 2, 208, "按住A 松开发送", 0x9AA6B8, false);
  cnDrawCenterAt(PW / 2, 223, hostOn ? "电脑已连接" : "启动电脑端脚本",
                 hostOn ? 0x39E75F : 0xFD8040, false);
}


static void voiceEnter() {
  app = APP_VOICE;
  if (!M5.Mic.isRunning()) {
    M5.Mic.setBufferReleaseCallback(nullptr, micReleaseCb);
    M5.Mic.begin();
  }
  voiceWarmUntil = millis() + 1100;
  voiceRec = false;
  voiceSentMs = 0;
  drawVoice();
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
  memset(wave, 0, sizeof(wave));
  waveIdx = 0;
  voiceStartMs = millis();
  voiceLastDraw = 0;
  if (soundOn) M5.Speaker.tone(1200, 30);
  drawVoice();
}

static void voiceStop() {
  if (!voiceRec) return;
  micActive = false;
  voiceRec = false;
  size_t n = micDone;
  voiceSentSamples = n;
  voiceSentMs = millis();
  voiceWaiting = true;
  if (soundOn) M5.Speaker.tone(800, 40);
  if (n > 1600) {
    Serial.printf("[voice] audio %u %u\n", (unsigned)n, 16000);
    Serial.write((const uint8_t*)micBuf, n * 2);
    Serial.flush();
  }
  drawVoice();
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

static void drawApp() {
  if (settingsOpen) { drawSettings(); return; }
  switch (app) {
    case APP_MENU:  drawMenu(); break;
    case APP_DICE:  drawAll(); break;
    case APP_TOOLS: drawTools(); break;
    case APP_PLANE: drawPlaneOver(); break;
    case APP_VOICE: drawVoice(); break;
  }
}

static void enterApp(uint8_t idx) {
  App target = (App)MENU_APPS[idx & 3];
  if (target == APP_DICE) {
    app = APP_DICE;
    drawAll();
  } else if (target == APP_TOOLS) {
    app = APP_TOOLS;
    toolEnter();
  } else if (target == APP_PLANE) {
    app = APP_PLANE;
    runPlaneGame();
    if (planeQuit) {
      app = APP_MENU;
      menuSel = menuPos((App)APP_PLANE);
      drawMenu();
    }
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
                "hist=%d app=%d menu=%d tool=%d bpm=%d sw=%lu hi=%u sk=%d pd=%d sips=[",
                (int)mode, playerCount, curPlayer, volumePct, soundOn ? 1 : 0,
                voiceOn ? 1 : 0, boardPage, histCount, (int)app, menuSel,
                (int)tool, bpm, (unsigned long)swElapsed(), planeHi,
                (int)settingsKind, planeDiff);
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
      if (app == APP_VOICE) drawVoice();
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
      if (app == APP_VOICE) drawVoice();
      Serial.println("[voice] text ok");
    }
    return;
  }

  int c = Serial.read();
  if (c == 'C') { receiveCards(); return; }

  if (c == 'r' && app == APP_DICE && mode != M_BOARD && !rolling && !settingsOpen) {
    doRoll();
  } else if (c == 'b' && !rolling) {
    if (settingsOpen) {
      settingsOpen = false;
      app = settingsReturn;
      drawApp();
    } else if (app == APP_MENU) {
      menuSel = (menuSel + 1) % 4;
      drawMenu();
      Serial.printf("[dice] menu=%d\n", menuSel);
    } else if (app == APP_DICE) {
      nextMode();
    } else if (app == APP_TOOLS) {
      tool = (Tool)((tool + 1) % T_COUNT);
      toolEnter();
      Serial.printf("[dice] tool=%d\n", (int)tool);
    } else if (app == APP_PLANE) {
      app = APP_MENU;
      menuSel = menuPos((App)APP_PLANE);
      drawMenu();
      Serial.println("[dice] app=0");
    } else {
      app = APP_MENU;
      menuSel = menuPos((App)APP_VOICE);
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
      settingsKind = (app == APP_PLANE) ? SK_PLANE : SK_DICE;
      settingsReturn = app;
      settingsOpen = true;
    }
    if (settingsOpen) drawSettings();
    else drawApp();
    Serial.printf("[dice] settings=%d sk=%d\n", settingsOpen ? 1 : 0, (int)settingsKind);
  } else if (c == 'G' && !rolling) {
    settingsKind = SK_PLANE;
    settingsReturn = app;
    settingsOpen = true;
    settingsItem = 0;
    drawSettings();
    Serial.println("[dice] settings=1 sk=1");
  } else if (c == 'g') {
    planeDiff = (planeDiff + 1) % 3;
    saveState();
    Serial.printf("[dice] diff=%d\n", planeDiff);
  } else if (c == 'k' && app == APP_DICE && mode != M_BOARD && !rolling && !settingsOpen) {
    skipPlayer();
  } else if (c == 'm' && !rolling) {
    settingsOpen = false;
    app = APP_MENU;
    drawMenu();
    Serial.println("[dice] app=0");
  } else if (c == 'n' && !rolling && app == APP_MENU) {
    menuSel = (menuSel + 1) % 4;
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
  Serial.setRxBufferSize(2048);
  Serial.begin(115200);

  M5.Lcd.setRotation(1);
  M5.Lcd.setBrightness(140);
  M5.Speaker.setVolume(90);

  randomSeed(esp_random());

  prefs.begin("dice", false);
  loadState();
  applyVolume();

  Serial.printf("[dice] boot ok v3.14 board=%d players=%d cur=%d vol=%d snd=%d vc=%d\n",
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
  if (prevApp == APP_VOICE && app != APP_VOICE) voiceExit();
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
          menuSel = (menuSel + 1) % 4;
          sfxClick();
          drawMenu();
        } else if (app == APP_DICE) {
          if (!comboUsed) nextMode();
        } else if (app == APP_TOOLS) {
          tool = (Tool)((tool + 1) % T_COUNT);
          sfxClick();
          toolEnter();
        } else if (app == APP_PLANE) {
          app = APP_MENU;
          menuSel = menuPos((App)APP_PLANE);
          drawMenu();
        } else {
          app = APP_MENU;
          menuSel = menuPos((App)APP_VOICE);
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

  // 语音录音刷新（电平/计时，6 秒自动停止）
  if (!rolling && app == APP_VOICE && voiceRec && millis() - voiceLastDraw > 80) {
    voiceLastDraw = millis();
    updateWave();
    drawVoice();
    if (millis() - voiceStartMs > 5900) voiceStop();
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
    } else if (app == APP_PLANE) {
      if (M5.BtnA.wasPressed()) {
        runPlaneGame();
        if (planeQuit) {
          app = APP_MENU;
          menuSel = menuPos((App)APP_PLANE);
          drawMenu();
        }
      }
    } else if (app == APP_VOICE) {
      if (M5.BtnA.wasPressed()) voiceStart();
      if (M5.BtnA.wasReleased()) voiceStop();
    }
  }

  if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) comboUsed = false;
  if (!M5.BtnA.isPressed()) aLongUsed = false;

  delay(10);
}
