/*
 * ─────────────────────────────────────────────────────────────
 *  StickS3 骰子喝酒 · v2.3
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
 *  v2.3 新增 :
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
static const int DIE_SIZE = 54;
static const int DIE_Y = 67;

enum Mode : uint8_t { M_ROLL = 0, M_DUEL, M_CARD, M_BOARD, M_COUNT };
static const char* MODE_NAME[M_COUNT] = { "摇骰喝酒", "比大小", "大冒险", "记分板" };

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

static void drawTopBar() {
  M5.Lcd.fillGradientRect(0, 0, SCR_W, 18, 0x2945, 0x0000,
                          lgfx::v1::fill_style_t::vertical_linear);
  cnDraw(6, 1, MODE_NAME[mode], C_TEXT, false);
  for (int i = 0; i < M_COUNT; ++i) {
    int dx = 104 + i * 11;
    if (i == mode) M5.Lcd.fillCircle(dx, 9, 3, C_CYAN);
    else M5.Lcd.fillCircle(dx, 9, 2, 0x4208);
  }
  drawBattery();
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
  M5.Lcd.fillScreen(C_BG);
  drawTopBar();
  drawTurnLine();
  if (mode == M_BOARD) { drawBoard(); return; }
  if (mode == M_CARD) drawCardPanel();
  else drawDiceZone();
  drawBottom();
}

static void drawSettings() {
  M5.Lcd.fillScreen(C_BG);
  M5.Lcd.fillGradientRect(0, 0, SCR_W, 18, 0x2945, 0x0000,
                          lgfx::v1::fill_style_t::vertical_linear);
  cnDraw(6, 1, "设置", C_TEXT, false);
  drawBattery();

  const char* labels[4] = { "玩家人数", "音量", "音效", "播报" };
  char vals[4][12];
  snprintf(vals[0], sizeof(vals[0]), "%d人", playerCount);
  snprintf(vals[1], sizeof(vals[1]), "%d%%", volumePct);
  snprintf(vals[2], sizeof(vals[2]), "%s", soundOn ? "开" : "关");
  snprintf(vals[3], sizeof(vals[3]), "%s", voiceOn ? "开" : "关");
  for (int i = 0; i < 4; ++i) {
    int y = 28 + i * 23;
    if (i == settingsItem) M5.Lcd.fillRoundRect(8, y - 3, 224, 21, 5, C_SEL);
    cnDraw(20, y, labels[i], i == settingsItem ? C_CYAN : C_TEXT, false);
    cnDrawRight(212, y, vals[i], i == settingsItem ? C_CYAN : C_DIM, false);
  }
  cnDrawCenter(116, "A调整 B换项 长按B返回", C_DIM, false);
}

static void drawTestPage() {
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
  drawAll();
  Serial.println("[dice] stats cleared");
}

static void printState() {
  Serial.printf("[dice] state mode=%d players=%d cur=%d vol=%d snd=%d vc=%d page=%d hist=%d sips=[",
                (int)mode, playerCount, curPlayer, volumePct, soundOn ? 1 : 0,
                voiceOn ? 1 : 0, boardPage, histCount);
  for (int i = 0; i < playerCount; ++i)
    Serial.printf("%d%s", sips[i], i + 1 < playerCount ? "," : "");
  Serial.println("]");
}

static void handleSerial() {
  if (!Serial.available()) return;
  int c = Serial.read();
  if (c == 'C') { receiveCards(); return; }
  if (c == 'r' && mode != M_BOARD && !rolling && !settingsOpen) doRoll();
  else if (c == 'b' && !rolling) {
    if (settingsOpen) {
      settingsOpen = false;
      drawAll();
    } else {
      nextMode();
    }
  } else if (c >= '1' && c <= '8' && !settingsOpen) {
    playerCount = c - '0';
    if (playerCount < 2) playerCount = 2;
    if (curPlayer >= playerCount) curPlayer = 0;
    saveState();
    drawAll();
    Serial.printf("[dice] players=%d\n", playerCount);
  } else if (c == 'c') {
    clearStats();
  } else if (c == 'p') {
    printState();
  } else if (c == 'v') {
    Serial.println("[dice] testpage");
    drawTestPage();
    delay(4000);
    drawAll();
  } else if (c == 's' && !rolling) {
    settingsOpen = !settingsOpen;
    if (settingsOpen) drawSettings();
    else drawAll();
    Serial.printf("[dice] settings=%d\n", settingsOpen ? 1 : 0);
  } else if (c == 'k' && mode != M_BOARD && !rolling && !settingsOpen) {
    skipPlayer();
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
  } else if (c == 'f' && mode == M_BOARD && !rolling) {
    boardPage = (boardPage + 1) % pageCount();
    drawAll();
    Serial.printf("[dice] page=%d\n", boardPage);
  } else if (c == 'j' && !rolling) {
    shakeSelfTest();
  }
}

static void splash() {
  M5.Lcd.fillScreen(C_BG);
  cnDrawCenter(12, "骰子喝酒", C_GOLD, true);
  drawDie(96, 66, 36, random(1, 7), C_DIEB);
  drawDie(144, 66, 36, random(1, 7), C_DIEB);
  cnDrawCenter(96, "摇一摇开桌", C_DIM, false);
  cnDrawCenter(114, "长按B设置", 0x632C, false);
  delay(300);
  if (soundOn) {
    M5.Speaker.tone(659, 70); delay(90);
    M5.Speaker.tone(988, 120);
  }
  delay(450);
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

  Serial.printf("[dice] boot ok v2.3 board=%d players=%d cur=%d vol=%d snd=%d vc=%d\n",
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

  splash();
  drawAll();
  inputLockUntil = millis() + 2200;
}

void loop() {
  M5.update();
  handleSerial();

  static uint32_t lastBeat = 0;
  if (millis() - lastBeat > 5000) {
    lastBeat = millis();
    Serial.printf("[dice] alive mode=%d p=%d\n", (int)mode, curPlayer + 1);
  }

  static uint32_t lastBatt = 0;
  if (!rolling && !settingsOpen && millis() - lastBatt > 15000) {
    lastBatt = millis();
    int b = M5.Power.getBatteryLevel();
    if (b >= 0 && b != battery) {
      battery = b;
      drawTopBar();
    }
  }

  bool locked = millis() < inputLockUntil;
  if (locked) {
    delay(10);
    return;
  }

  // B 键: 短按(设置内=换项, 设置外=切模式) / 长按(开关设置)
  if (!rolling) {
    if (M5.BtnB.pressedFor(700) && !bLongUsed && !comboUsed) {
      bLongUsed = true;
      settingsOpen = !settingsOpen;
      sfxClick();
      if (settingsOpen) drawSettings();
      else drawAll();
    }
    if (M5.BtnB.wasReleased()) {
      if (!bLongUsed) {
        if (settingsOpen) {
          settingsItem = (settingsItem + 1) % 4;
          sfxClick();
          drawSettings();
        } else if (!comboUsed) {
          nextMode();
        }
      }
      bLongUsed = false;
    }
  }

  if (settingsOpen) {
    if (M5.BtnA.wasPressed()) {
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
      Serial.printf("[dice] set item=%d players=%d vol=%d snd=%d vc=%d\n",
                    settingsItem, playerCount, volumePct, soundOn ? 1 : 0, voiceOn ? 1 : 0);
    }
    delay(10);
    return;
  }

  if (!rolling) {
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
  }

  if (!M5.BtnA.isPressed() && !M5.BtnB.isPressed()) comboUsed = false;

  delay(10);
}
