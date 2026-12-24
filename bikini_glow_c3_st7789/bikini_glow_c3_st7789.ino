/*
 * ESP32-C3 SuperMini + 1.54" ST7789 (8针) + MPU6050 + 实体按键
 * 风格：深海黑底微光荧光线稿风（精致 NPC 全随机版）
 *
 * 已按你的实物接线图（fishtank-v2-wiring-v2.jpg）完全对应引脚：
 *   [ST7789]            [MPU6050]           [按键]
 *   BL   -> GPIO 5      SDA -> GPIO 8       一脚 -> GPIO 1
 *   SCL  -> GPIO 6      SCL -> GPIO 9       另一脚 -> GND
 *   SDA  -> GPIO 7      VCC -> 3.3V         （短按按键可直接切换 5 个模式！）
 *   CS   -> GPIO 10     GND -> GND
 *   RST  -> GPIO 4
 *   DC   -> GPIO 3
 *   VCC  -> 3.3V
 *   GND  -> GND
 */

#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <math.h>
#include <sys/time.h>

// ===================== 严格对应你的接线图 =====================
#define TFT_BLK   5
#define TFT_SCLK  6
#define TFT_MOSI  7
#define TFT_CS    10
#define TFT_RST   4
#define TFT_DC    3

#define MPU_SDA   8
#define MPU_SCL   9
#define MPU_ADDR  0x68

#define BTN_PIN   1

#define SCREEN_W  240
#define SCREEN_H  240

const char* AP_SSID = "BikiniGlow";
const char* AP_PASS = "12345678";

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);
WebServer server(80);

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

const uint16_t C_BG     = rgb(3, 8, 18);
const uint16_t C_CYAN   = rgb(34, 211, 238);
const uint16_t C_TEAL   = rgb(45, 190, 170);
const uint16_t C_ORB    = rgb(85, 225, 208);
const uint16_t C_PURPLE = rgb(124, 131, 253);
const uint16_t C_SPONGE = rgb(253, 224, 71);
const uint16_t C_PAT    = rgb(255, 126, 182); // 粉色派大星
const uint16_t C_LIME   = rgb(134, 239, 172); // 派大星绿短裤
const uint16_t C_CORAL  = rgb(251, 113, 133);
const uint16_t C_PINK   = rgb(244, 114, 182);
const uint16_t C_GOLD   = rgb(253, 224, 71);
const uint16_t C_BLUE   = rgb(96, 165, 250);
const uint16_t C_GREEN  = rgb(74, 222, 128);
const uint16_t C_WHITE  = 0xFFFF;

const uint16_t FW_COLORS[6] = { C_CYAN, C_PURPLE, C_PINK, C_GOLD, C_GREEN, C_WHITE };

volatile int g_mode = 0, g_fwType = 0, g_clkTheme = 0, g_bri = 235;
volatile bool g_redraw = true, g_mpuOk = false, g_sleep = false, g_autoFlipSleep = false;
float g_tiltX = 0.0f, g_tiltY = 0.0f, g_tempC = 26.0f;
unsigned long g_lastShake = 0, g_lastMpu = 0, g_lastBtn = 0;

float g_sbX = 104.0f, g_sbY = 160.0f;
int g_sbPrevX = 104, g_sbPrevY = 160, g_score = 0, g_prevScore = -1, g_swingTimer = 0;

volatile bool g_pomoRun = false;
volatile int g_pomoSec = 25 * 60;
const int POMO_TOTAL = 25 * 60;
int g_prevPomoSec = -1, g_prevMin = -1;
unsigned long g_lastPomoTick = 0;

struct Actor { bool active; uint8_t type; float x, y, vx; int px, py; };
struct Orb { float x, y, spd; uint8_t r; int px, py; };
struct Jelly { float x, y, vx, vy, ph; int px, py; uint16_t col; bool gold; };
struct Rocket { float x, y, ty, vy; int px, py; uint16_t col; uint8_t type; bool active; };
struct Spark { float x, y, vx, vy, g; int px, py; uint16_t col; int life, maxL; bool active; };

#define MAX_ACTORS 4
Actor g_actors[MAX_ACTORS];
unsigned long g_nextSpawnMs = 0;
Orb g_orbs[12];
Jelly g_sceneJ[2] = { { 96, 118, 0, 0, 0.4f, 96, 118, C_PURPLE, false }, { 156, 146, 0, 0, 2.1f, 156, 146, C_CYAN, false } };
Jelly g_gameJ[4] = {
  { 36, 48, 0.9f, 0.45f, 0.0f, 36, 48, C_PURPLE, false },
  { 96, 86, -0.8f, 0.5f, 1.4f, 96, 86, C_CYAN, false },
  { 156, 54, 1.0f, -0.45f, 2.8f, 156, 54, C_PURPLE, false },
  { 204, 92, -0.75f, -0.4f, 4.1f, 204, 92, C_GOLD, true }
};
Rocket g_rock[3];
Spark g_spk[110];
unsigned long g_lastFrame = 0, g_lastFw = 0;
float g_t = 0.0f;

void initMPU() {
  Wire.begin(MPU_SDA, MPU_SCL);
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x6B); Wire.write(0x00);
  g_mpuOk = (Wire.endTransmission() == 0);
}
void launchFw(int tx, int ty, uint8_t forced);

void readMPU() {
  if (!g_mpuOk) return;
  Wire.beginTransmission(MPU_ADDR); Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return;
  if (Wire.requestFrom(MPU_ADDR, 8, true) != 8) return;
  int16_t ax = (Wire.read() << 8) | Wire.read();
  int16_t ay = (Wire.read() << 8) | Wire.read();
  int16_t az = (Wire.read() << 8) | Wire.read();
  int16_t rt = (Wire.read() << 8) | Wire.read();

  float gfx = ax / 16384.0f, gfy = ay / 16384.0f, gfz = az / 16384.0f;
  g_tiltX = g_tiltX * 0.76f + constrain(gfx * 1.5f, -1.0f, 1.0f) * 0.24f;
  g_tiltY = g_tiltY * 0.76f + constrain(gfy * 1.5f, -1.0f, 1.0f) * 0.24f;
  g_tempC = g_tempC * 0.9f + (rt / 340.0f + 36.53f) * 0.1f;

  // 默认关闭扣放自动息屏，防止 MPU6050 装反导致一开机屏幕纯黑（可在网页手动开启）
  if (g_autoFlipSleep) {
    bool down = (gfz < -0.78f);
    if (down != g_sleep) { g_sleep = down; analogWrite(TFT_BLK, g_sleep ? 0 : g_bri); }
  }

  float mag = sqrtf(gfx * gfx + gfy * gfy + gfz * gfz);
  if (mag > 2.0f && millis() - g_lastShake > 850) {
    g_lastShake = millis();
    if (g_mode == 1) g_swingTimer = 14;
    else if (g_mode == 2) { launchFw(60, 72, g_fwType); launchFw(120, 52, g_fwType); launchFw(180, 74, g_fwType); }
  }
}

void drawSpongeBob(int x, int y, int dir, bool withNet, bool erase, bool swing) {
  if (erase) { tft.fillRect(x - 24, y - 24, withNet ? 76 : 50, 56, C_BG); return; }
  tft.drawFastVLine(x - 6, y + 14, 10, C_SPONGE);
  tft.drawFastVLine(x + 6, y + 14, 10, C_SPONGE);
  tft.drawRoundRect(x - 11, y + 23, 7, 4, 1, C_SPONGE);
  tft.drawRoundRect(x + 4, y + 23, 7, 4, 1, C_SPONGE);
  tft.drawRoundRect(x - 14, y - 18, 28, 26, 3, C_SPONGE);
  tft.drawCircle(x - 9, y - 12, 2, C_SPONGE);
  tft.drawCircle(x + 10, y - 10, 1, C_SPONGE);
  tft.drawCircle(x - 9, y + 2, 1, C_SPONGE);
  tft.drawFastHLine(x - 14, y + 7, 28, C_WHITE);
  tft.drawFastHLine(x - 14, y + 11, 28, C_WHITE);
  tft.drawRect(x - 13, y + 11, 26, 4, C_SPONGE);
  tft.drawTriangle(x - 2, y + 7, x + 2, y + 7, x, y + 15, C_CORAL);
  tft.drawCircle(x - 5, y - 7, 4, C_WHITE);
  tft.drawCircle(x + 5, y - 7, 4, C_WHITE);
  tft.fillCircle(x - 4, y - 7, 1, C_CYAN);
  tft.fillCircle(x + 6, y - 7, 1, C_CYAN);
  tft.drawCircle(x, y - 3, 2, C_SPONGE);
  tft.drawFastHLine(x - 5, y + 2, 10, C_SPONGE);
  tft.drawRect(x - 3, y + 3, 2, 3, C_WHITE);
  tft.drawRect(x + 1, y + 3, 2, 3, C_WHITE);
  tft.drawLine(x - 14, y - 1, x - 20, y - 6, C_SPONGE);
  if (withNet) {
    int ny = swing ? -18 : -8;
    tft.drawLine(x + 14, y - 1, x + 30, y + ny, C_SPONGE);
    tft.drawCircle(x + 36, y + ny - 1, 8, C_CYAN);
    tft.drawLine(x + 30, y + ny - 6, x + 42, y + ny + 4, C_CYAN);
  } else {
    tft.drawLine(x + 14, y - 1, x + 20, y - 5, C_SPONGE);
  }
}

void drawPatrick(int x, int y) {
  tft.drawLine(x, y - 24, x - 8, y - 3, C_PAT);
  tft.drawLine(x, y - 24, x + 8, y - 3, C_PAT);
  tft.drawLine(x - 8, y - 3, x - 19, y + 4, C_PAT);
  tft.drawLine(x + 8, y - 3, x + 19, y + 4, C_PAT);
  tft.drawLine(x - 19, y + 4, x - 10, y + 11, C_PAT);
  tft.drawLine(x + 19, y + 4, x + 10, y + 11, C_PAT);
  tft.drawLine(x - 10, y + 11, x - 11, y + 24, C_PAT);
  tft.drawLine(x + 10, y + 11, x + 11, y + 24, C_PAT);
  tft.drawLine(x - 11, y + 24, x - 3, y + 18, C_PAT);
  tft.drawLine(x + 11, y + 24, x + 3, y + 18, C_PAT);
  tft.drawFastHLine(x - 3, y + 18, 6, C_PAT);
  tft.drawRect(x - 10, y + 11, 20, 7, C_LIME);
  tft.fillCircle(x - 5, y + 14, 1, C_PURPLE);
  tft.fillCircle(x + 5, y + 15, 1, C_PURPLE);
  tft.drawCircle(x - 3, y - 8, 3, C_WHITE);
  tft.drawCircle(x + 3, y - 8, 3, C_WHITE);
  tft.fillRect(x - 4, y - 9, 2, 2, C_WHITE);
  tft.fillRect(x + 2, y - 9, 2, 2, C_WHITE);
  tft.drawFastHLine(x - 6, y - 13, 4, C_PAT);
  tft.drawFastHLine(x + 2, y - 13, 4, C_PAT);
  tft.drawFastHLine(x - 4, y - 1, 8, C_PAT);
}

void drawJelly(int x, int y, uint16_t col, bool erase) {
  if (erase) { tft.fillRect(x - 11, y - 11, 22, 32, C_BG); return; }
  tft.drawCircle(x, y, 8, col); tft.fillRect(x - 9, y + 1, 18, 9, C_BG);
  tft.drawFastHLine(x - 8, y + 1, 16, col);
  tft.drawFastVLine(x - 4, y + 2, 14, col); tft.drawFastVLine(x, y + 2, 16, col); tft.drawFastVLine(x + 4, y + 2, 14, col);
}

void drawSeaweed(int bx, int by) {
  tft.drawLine(bx - 10, by, bx - 6, by - 46, C_TEAL);
  tft.drawLine(bx - 2, by, bx + 4, by - 60, C_TEAL);
  tft.drawLine(bx + 8, by, bx + 14, by - 38, C_TEAL);
}

void spawnActor(int forcedType) {
  int slot = -1;
  for (int i = 0; i < MAX_ACTORS; i++) if (!g_actors[i].active) { slot = i; break; }
  if (slot < 0) return;

  uint8_t tp = (forcedType >= 0) ? forcedType : random(0, 12);
  bool left = (random(0, 2) == 0);
  float y = random(52, 165);
  float vx = (left ? 1.0f : -1.0f) * (0.45f + random(0, 55) / 100.0f);
  if (tp <= 3) { y = 176; vx = (left ? 0.45f : -0.45f); }
  else if (tp == 4) { y = 198; vx = (left ? 0.30f : -0.30f); }
  else if (tp == 5 || tp == 9) { y = random(46, 98); vx = (left ? 0.72f : -0.72f); }
  else if (tp == 11) { y = random(82, 152); vx = (left ? 0.28f : -0.28f); }

  g_actors[slot] = { true, tp, left ? -28.0f : 268.0f, y, vx, left ? -28 : 268, (int)y };
}

void drawActor(int x, int y, uint8_t tp, int dir, bool erase) {
  if (tp == 0) { drawSpongeBob(x, y, dir, false, erase, false); return; }
  if (erase) { tft.fillRect(x - 30, y - 28, 60, 58, C_BG); return; }

  switch (tp) {
    case 1: drawPatrick(x, y); break;
    case 2:
      tft.drawRoundRect(x - 10, y - 24, 20, 20, 9, C_TEAL);
      tft.drawRoundRect(x - 3, y - 10, 6, 11, 2, C_TEAL);
      tft.drawCircle(x - 4, y - 14, 2, C_WHITE); tft.drawCircle(x + 4, y - 14, 2, C_WHITE);
      tft.drawFastHLine(x - 6, y - 15, 12, C_TEAL);
      tft.drawRoundRect(x - 6, y + 3, 12, 10, 2, C_GOLD);
      for (int i = -2; i <= 2; i += 2) tft.drawFastVLine(x + i * 2, y + 13, 11, C_TEAL);
      break;
    case 3:
      tft.drawRoundRect(x - 12, y - 6, 24, 16, 6, C_CORAL);
      tft.drawLine(x - 5, y - 6, x - 6, y - 17, C_CORAL); tft.drawLine(x + 5, y - 6, x + 6, y - 17, C_CORAL);
      tft.drawCircle(x - 6, y - 18, 2, C_CORAL); tft.drawCircle(x + 6, y - 18, 2, C_CORAL);
      tft.drawCircle(x - 18, y - 7, 5, C_CORAL); tft.drawCircle(x + 18, y - 7, 5, C_CORAL);
      tft.drawFastHLine(x - 11, y + 6, 22, C_CYAN);
      tft.drawFastVLine(x - 7, y + 10, 10, C_CORAL); tft.drawFastVLine(x + 7, y + 10, 10, C_CORAL);
      break;
    case 4:
      tft.drawCircle(x - dir * 3, y - 4, 10, C_PINK); tft.drawCircle(x - dir * 3, y - 4, 6, C_PINK);
      tft.drawCircle(x - dir * 3, y - 4, 2, C_PINK); tft.drawFastHLine(x - 13, y + 6, 26, C_CYAN);
      tft.drawLine(x + dir * 10, y + 5, x + dir * 13, y - 9, C_CYAN);
      tft.drawLine(x + dir * 6, y + 5, x + dir * 8, y - 10, C_CYAN);
      tft.drawCircle(x + dir * 13, y - 10, 2, C_CYAN); tft.drawCircle(x + dir * 8, y - 11, 2, C_CYAN);
      break;
    case 5:
      tft.drawTriangle(x + dir * 22, y, x - dir * 15, y - 11, x - dir * 15, y + 7, C_CYAN);
      tft.drawLine(x - dir * 15, y - 2, x - dir * 28, y + 3, C_CYAN);
      tft.fillRect(x + dir * 12, y - 2, 2, 2, C_WHITE);
      break;
    case 6:
      tft.drawRoundRect(x - 10, y - 5, 20, 11, 5, C_CYAN);
      tft.drawTriangle(x - dir * 10, y, x - dir * 17, y - 5, x - dir * 17, y + 5, C_CYAN);
      tft.drawFastVLine(x, y - 4, 9, C_CYAN); tft.fillRect(x + dir * 5, y - 2, 2, 2, C_WHITE);
      break;
    case 7:
      tft.drawCircle(x, y, 8, C_PURPLE);
      tft.drawTriangle(x - dir * 8, y, x - dir * 15, y - 5, x - dir * 15, y + 5, C_PURPLE);
      tft.drawLine(x + dir * 5, y - 7, x + dir * 14, y - 12, C_PURPLE);
      tft.fillCircle(x + dir * 15, y - 9, 2, C_GOLD);
      break;
    case 8:
      tft.drawCircle(x, y, 8, C_GOLD);
      tft.drawFastHLine(x - 12, y, 4, C_GOLD); tft.drawFastHLine(x + 8, y, 4, C_GOLD);
      tft.drawFastVLine(x, y - 12, 4, C_GOLD); tft.drawFastVLine(x, y + 8, 4, C_GOLD);
      tft.drawCircle(x + dir * 3, y - 2, 2, C_GOLD);
      break;
    case 9:
      tft.drawTriangle(x + dir * 20, y, x - dir * 16, y - 7, x - dir * 16, y + 7, C_BLUE);
      tft.drawTriangle(x, y - 4, x - dir * 5, y - 13, x - dir * 9, y - 3, C_BLUE);
      tft.drawTriangle(x - dir * 16, y, x - dir * 24, y - 7, x - dir * 24, y + 7, C_BLUE);
      break;
    case 10:
      tft.drawTriangle(x + dir * 11, y, x - dir * 4, y - 14, x - dir * 4, y + 14, C_PINK);
      tft.drawFastVLine(x - dir * 1, y - 10, 20, C_PINK);
      tft.drawTriangle(x - dir * 4, y, x - dir * 13, y - 4, x - dir * 13, y + 4, C_PINK);
      break;
    case 11:
      tft.drawCircle(x, y - 8, 4, C_GREEN); tft.drawFastHLine(x + dir * 4, y - 8, 6, C_GREEN);
      tft.drawFastVLine(x, y - 4, 14, C_GREEN); tft.drawCircle(x - dir * 2, y + 11, 3, C_GREEN);
      break;
  }
}

void drawOrbs() {
  for (int i = 0; i < 12; i++) {
    Orb& o = g_orbs[i]; tft.fillCircle(o.px, o.py, o.r, C_BG);
    o.y -= o.spd; o.x += g_tiltX * 0.35f;
    if (o.y < 6) { o.y = 216; o.x = random(12, 228); }
    o.px = (int)o.x; o.py = (int)o.y; tft.fillCircle(o.px, o.py, o.r, C_ORB);
  }
}

void stepBikini() {
  drawOrbs();
  if (millis() > g_nextSpawnMs) { spawnActor(-1); g_nextSpawnMs = millis() + random(2200, 4400); }
  for (int i = 0; i < MAX_ACTORS; i++) {
    Actor& a = g_actors[i]; if (!a.active) continue;
    int dir = a.vx >= 0 ? 1 : -1;
    drawActor(a.px, a.py, a.type, dir, true);
    a.x += a.vx + g_tiltX * 0.2f;
    if (a.type != 4) a.y += sinf(g_t * 2.0f + i) * 0.22f;
    if (a.x < -38 || a.x > 278) { a.active = false; continue; }
    a.px = (int)a.x; a.py = (int)a.y;
    drawActor(a.px, a.py, a.type, dir, false);
  }
  for (int i = 0; i < 2; i++) {
    Jelly& j = g_sceneJ[i]; drawJelly(j.px, j.py, C_BG, true);
    j.px = constrain((int)(j.x + sinf(g_t * 1.1f + j.ph) * 14 + g_tiltX * 18), 20, 220);
    j.py = constrain((int)(j.y + sinf(g_t * 1.6f + i) * 9 + g_tiltY * 12), 26, 190);
    drawJelly(j.px, j.py, j.col, false);
  }
}

void stepCatchGame() {
  drawSpongeBob(g_sbPrevX, g_sbPrevY, 1, true, true, false);
  g_sbX = constrain(g_sbX + g_tiltX * 3.8f, 20.0f, 184.0f);
  g_sbY = constrain(g_sbY + g_tiltY * 3.4f, 44.0f, 202.0f);
  bool sw = (g_swingTimer > 0); if (sw) g_swingTimer--;
  g_sbPrevX = (int)g_sbX; g_sbPrevY = (int)g_sbY;
  drawSpongeBob(g_sbPrevX, g_sbPrevY, 1, true, false, sw);

  int netX = g_sbPrevX + 36, netY = g_sbPrevY + (sw ? -18 : -8), hitR = sw ? 38 : 24;
  for (int i = 0; i < 4; i++) {
    Jelly& j = g_gameJ[i]; drawJelly(j.px, j.py, C_BG, true);
    j.x += j.vx; j.y += j.vy;
    if (j.x < 18 || j.x > 222) j.vx = -j.vx;
    if (j.y < 30 || j.y > 186) j.vy = -j.vy;
    if (sqrtf((j.x - netX) * (j.x - netX) + (j.y - netY) * (j.y - netY)) < hitR) {
      g_score += j.gold ? 3 : 1;
      j.x = random(24, 216); j.y = random(30, 100);
      j.gold = (random(0, 4) == 0);
      j.col = j.gold ? C_GOLD : (random(0, 2) ? C_PURPLE : C_CYAN);
    }
    j.px = (int)j.x; j.py = (int)j.y; drawJelly(j.px, j.py, j.col, false);
  }
  if (g_score != g_prevScore) {
    g_prevScore = g_score;
    tft.fillRect(0, 0, 130, 22, C_BG); tft.setTextSize(2); tft.setTextColor(C_CYAN);
    tft.setCursor(8, 4); tft.printf("SCORE %d", g_score);
  }
}

void spawnSpark(float cx, float cy, float vx, float vy, uint16_t col, int life, float g) {
  for (int i = 0; i < 110; i++) if (!g_spk[i].active) { g_spk[i] = { cx, cy, vx, vy, g, (int)cx, (int)cy, col, life, life, true }; return; }
}
void launchFw(int tx, int ty, uint8_t forced) {
  tx = constrain(tx, 24, 216); ty = constrain(ty, 30, 150);
  uint8_t tp = (forced == 0) ? random(1, 7) : forced;
  for (int i = 0; i < 3; i++) if (!g_rock[i].active) { g_rock[i] = { (float)tx, 234.0f, (float)ty, -5.0f, tx, 234, FW_COLORS[random(0, 6)], tp, true }; return; }
}
void explodeFw(float cx, float cy, uint16_t col, uint8_t tp) {
  uint16_t alt = FW_COLORS[random(0, 6)];
  if (tp == 1) for (int i = 0; i < 24; i++) { float a = 2 * PI * i / 24, s = 1.5f + random(0, 18) / 10.0f; spawnSpark(cx, cy, cosf(a) * s, sinf(a) * s, (i % 4 == 0) ? C_WHITE : col, 30, 0.055f); }
  else if (tp == 2) { for (int i = 0; i < 18; i++) { float a = 2 * PI * i / 18; spawnSpark(cx, cy, cosf(a) * 2.6f, sinf(a) * 2.6f, col, 34, 0.04f); } for (int i = 0; i < 12; i++) { float a = 2 * PI * i / 12; spawnSpark(cx, cy, cosf(a) * 1.3f, sinf(a) * 1.3f, alt, 28, 0.035f); } }
  else if (tp == 3) for (int i = 0; i < 22; i++) { float a = 2 * PI * i / 22, s = 0.8f + random(0, 18) / 10.0f; spawnSpark(cx, cy, cosf(a) * s, sinf(a) * s - 0.4f, (i % 3 == 0) ? C_GOLD : col, 42, 0.08f); }
  else if (tp == 4) for (int i = 0; i < 26; i++) { float a = 2 * PI * i / 26; spawnSpark(cx, cy, 16 * powf(sinf(a), 3) * 0.16f, -(13 * cosf(a) - 5 * cosf(2 * a) - 2 * cosf(3 * a) - cosf(4 * a)) * 0.16f, (i % 5 == 0) ? C_WHITE : C_PINK, 36, 0.032f); }
  else if (tp == 5) for (int i = 0; i < 25; i++) { float a = 2 * PI * i / 25, sr = (i % 5 < 3) ? (1.2f + (i % 3) * 0.6f) : (2.4f - (i % 3) * 0.45f); spawnSpark(cx, cy, cosf(a - PI / 2) * sr, sinf(a - PI / 2) * sr, C_GOLD, 34, 0.038f); }
  else for (int i = 0; i < 26; i++) { float a = i * 0.55f, s = 0.5f + i * 0.08f; spawnSpark(cx, cy, cosf(a) * s, sinf(a) * s, (i % 3 == 0) ? alt : col, 36, 0.045f); }
}
void stepFireworks() {
  if (millis() - g_lastFw > 1050) { g_lastFw = millis(); launchFw(random(36, 204), random(36, 128), g_fwType); }
  for (int i = 0; i < 3; i++) { Rocket& r = g_rock[i]; if (!r.active) continue; tft.drawFastVLine(r.px, r.py, 7, C_BG); r.y += r.vy; if (r.y <= r.ty) { r.active = false; explodeFw(r.x, r.y, r.col, r.type); continue; } r.px = (int)r.x; r.py = (int)r.y; tft.drawFastVLine(r.px, r.py, 7, r.col); }
  for (int i = 0; i < 110; i++) { Spark& s = g_spk[i]; if (!s.active) continue; tft.fillRect(s.px, s.py, 2, 2, C_BG); s.x += s.vx; s.y += s.vy; s.vy += s.g; s.vx *= 0.96f; s.vy *= 0.96f; if (--s.life <= 0 || s.x < 0 || s.x >= 238 || s.y < 0 || s.y >= 238) { s.active = false; continue; } s.px = (int)s.x; s.py = (int)s.y; tft.fillRect(s.px, s.py, 2, 2, (s.life > s.maxL * 0.78f) ? C_WHITE : s.col); }
}
void stepPomodoro() {
  if (g_pomoSec == g_prevPomoSec) return; g_prevPomoSec = g_pomoSec;
  tft.fillRect(28, 86, 184, 52, C_BG); tft.setTextSize(4); tft.setTextColor(C_CYAN); tft.setCursor(58, 96); tft.printf("%02d:%02d", g_pomoSec / 60, g_pomoSec % 60);
  int barW = 180, filled = (int)(barW * (1.0f - (float)g_pomoSec / POMO_TOTAL)); tft.fillRect(30, 168, barW, 8, rgb(21, 37, 62)); tft.fillRect(30, 168, filled, 8, C_CYAN);
}
void stepClock() {
  time_t tn = time(nullptr); struct tm* ti = localtime(&tn);
  if (ti->tm_min == g_prevMin && !g_redraw) return; g_prevMin = ti->tm_min;
  uint16_t bg = g_clkTheme ? rgb(12, 8, 5) : C_BG, fg = g_clkTheme ? rgb(251, 146, 60) : C_CYAN;
  tft.fillScreen(bg); tft.setTextColor(fg); tft.setTextSize(5); tft.setCursor(44, 88); tft.printf("%02d:%02d", ti->tm_hour, ti->tm_min);
  tft.setTextSize(2); tft.setTextColor(rgb(148, 163, 184)); tft.setCursor(52, 152); tft.printf("%04d-%02d-%02d", ti->tm_year + 1900, ti->tm_mon + 1, ti->tm_mday);
  tft.setCursor(84, 186); tft.printf("%.1f C", g_tempC);
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="zh-CN"><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>微光比奇堡控制台</title>
<style>
:root{--bg:#030712;--c:#0b1220;--l:#1e3252;--cy:#22d3ee;--pk:#ff7eb6;--pu:#818cf8;--t:#e2e8f0}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;padding:14px;font-family:-apple-system,sans-serif;background:var(--bg);color:var(--t)}
.w{max-width:420px;margin:0 auto;display:flex;flex-direction:column;gap:12px}
h1{margin:0;font-size:18px;display:flex;justify-content:space-between;align-items:center}
.card{background:var(--c);border:1px solid var(--l);border-radius:14px;padding:12px}
.g5{display:grid;grid-template-columns:repeat(5,1fr);gap:5px}
.g3{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}
.g2{display:grid;grid-template-columns:repeat(2,1fr);gap:8px}
button{border:1px solid var(--l);background:#14223a;color:#fff;padding:8px 4px;border-radius:9px;font-size:12px}
button.a{background:rgba(34,211,238,.22);border-color:var(--cy);font-weight:600}
button.pk{background:rgba(255,126,182,.2);border-color:var(--pk)}
button.p{background:rgba(129,140,248,.22);border-color:var(--pu);font-weight:600}
.pad{width:100%;aspect-ratio:1/1;border:1px dashed var(--cy);border-radius:12px;background:#02060e;display:flex;align-items:center;justify-content:center;color:var(--cy);font-size:13px;margin-top:8px}
input[type=range]{width:100%;accent-color:var(--cy)}
.lb{font-size:12px;color:#7e93b3;margin-bottom:7px;display:flex;justify-content:space-between}
</style></head><body><div class="w">
<h1>BikiniGlow <span style="font-size:11px;color:var(--cy)" id="inf">ST7789</span></h1>
<div class="card"><div class="lb"><span>切换纯净模式（按键亦可切换）</span><span>全随机生态</span></div>
<div class="g5" id="mb">
<button data-m="0" class="a">比奇堡</button><button data-m="1">抓水母</button>
<button data-m="2">烟花</button><button data-m="3">番茄钟</button><button data-m="4">时钟</button>
</div></div>
<div class="card"><div class="lb"><span>召唤角色 & 6种深海鱼</span></div>
<div class="g3">
<button onclick="api('/sp?t=0')">海绵宝宝</button><button class="pk" onclick="api('/sp?t=1')">粉色派大星</button><button onclick="api('/sp?t=2')">章鱼哥</button>
<button onclick="api('/sp?t=3')">蟹老板</button><button onclick="api('/sp?t=4')">小蜗</button><button onclick="api('/sp?t=5')">魔鬼鱼</button>
<button onclick="api('/sp?t=6')">热带鱼</button><button onclick="api('/sp?t=7')">灯笼鱼</button><button onclick="api('/sp?t=8')">河豚</button>
<button onclick="api('/sp?t=9')">小鲨鱼</button><button onclick="api('/sp?t=10')">神仙鱼</button><button onclick="api('/sp?t=11')">海马</button>
</div></div>
<div class="card"><div class="lb"><span>6 种烟花（点下方指哪炸哪）</span></div>
<div class="g3" id="fb">
<button data-f="0" class="a">随机</button><button data-f="1">菊花</button><button data-f="2">双环</button>
<button data-f="3">柳垂</button><button data-f="4">爱心</button><button data-f="5">五角星</button>
<button data-f="6">螺旋</button><button class="p" style="grid-column:span 2" onclick="api('/salvo')">连发 3 朵</button>
</div><div class="pad" id="pad">点此放烟花</div></div>
<div class="card"><div class="lb"><span>番茄钟 / 时钟 / 游戏 / 亮度</span></div>
<div class="g2" style="margin-bottom:8px"><button onclick="api('/pomo?a=toggle')">开始/暂停番茄钟</button><button onclick="api('/pomo?a=reset')">重置番茄钟</button></div>
<div class="g2" style="margin-bottom:8px"><button onclick="clk=1-clk;api('/set?clk='+clk)">切换时钟配色</button><button onclick="api('/resetscore')">重置抓水母分</button></div>
<div class="g2" style="margin-bottom:8px"><button id="flipBtn" onclick="fl=1-fl;this.classList.toggle('a',fl);api('/set?flip='+fl)">扣放息屏：关</button><button onclick="api('/set?bri=255')">恢复最亮</button></div>
<input type="range" min="30" max="255" value="235" onchange="api('/set?bri='+this.value)"></div>
</div><script>
let clk=0,fl=0;const api=u=>fetch(u).catch(()=>{});
api('/time?ts='+(Math.floor(Date.now()/1000)-(new Date().getTimezoneOffset()*60)));
setInterval(()=>fetch('/st').then(r=>r.json()).then(d=>document.getElementById('inf').textContent=`${d.t.toFixed(1)}°C · 分${d.s}`).catch(()=>{}),4000);
const grp=(id,at,p)=>document.querySelectorAll(`#${id} button[${at}]`).forEach(b=>b.onclick=()=>{document.querySelectorAll(`#${id} button[${at}]`).forEach(x=>x.classList.remove('a'));b.classList.add('a');api(`/set?${p}=${b.getAttribute(at)}`);});
grp('mb','data-m','mode');grp('fb','data-f','fw');
document.getElementById('pad').addEventListener('pointerdown',e=>{const r=e.currentTarget.getBoundingClientRect();api(`/fire?x=${Math.round((e.clientX-r.left)/r.width*240)}&y=${Math.round((e.clientY-r.top)/r.height*240)}`);});
</script></body></html>
)rawliteral";

void setupRoutes() {
  server.on("/", []() { server.send_P(200, "text/html; charset=utf-8", INDEX_HTML); });
  server.on("/st", []() { char b[48]; snprintf(b, sizeof(b), "{\"t\":%.1f,\"s\":%d}", g_tempC, g_score); server.send(200, "application/json", b); });
  server.on("/time", []() { if (server.hasArg("ts")) { struct timeval tv = { .tv_sec = (time_t)server.arg("ts").toInt(), .tv_usec = 0 }; settimeofday(&tv, nullptr); g_prevMin = -1; } server.send(200, "text/plain", "OK"); });
  server.on("/set", []() {
    if (server.hasArg("mode")) { g_mode = constrain(server.arg("mode").toInt(), 0, 4); g_redraw = true; }
    if (server.hasArg("fw")) g_fwType = constrain(server.arg("fw").toInt(), 0, 6);
    if (server.hasArg("clk")) { g_clkTheme = server.arg("clk").toInt() ? 1 : 0; g_prevMin = -1; }
    if (server.hasArg("flip")) { g_autoFlipSleep = (server.arg("flip").toInt() == 1); if (!g_autoFlipSleep) { g_sleep = false; analogWrite(TFT_BLK, g_bri); } }
    if (server.hasArg("bri")) { g_bri = constrain(server.arg("bri").toInt(), 30, 255); if (!g_sleep) analogWrite(TFT_BLK, g_bri); }
    server.send(200, "text/plain", "OK");
  });
  server.on("/sp", []() { spawnActor(constrain(server.arg("t").toInt(), 0, 11)); server.send(200, "text/plain", "OK"); });
  server.on("/resetscore", []() { g_score = 0; g_prevScore = -1; server.send(200, "text/plain", "OK"); });
  server.on("/fire", []() { launchFw(server.arg("x").toInt(), server.arg("y").toInt(), g_fwType); server.send(200, "text/plain", "OK"); });
  server.on("/salvo", []() { launchFw(56, 70, g_fwType); launchFw(120, 56, g_fwType); launchFw(184, 74, g_fwType); server.send(200, "text/plain", "OK"); });
  server.on("/pomo", []() { if (server.arg("a") == "toggle") g_pomoRun = !g_pomoRun; if (server.arg("a") == "reset") { g_pomoRun = false; g_pomoSec = POMO_TOTAL; } g_prevPomoSec = -1; server.send(200, "text/plain", "OK"); });
  server.begin();
}

void setup() {
  Serial.begin(115200);
  pinMode(TFT_BLK, OUTPUT);
  analogWrite(TFT_BLK, g_bri);
  pinMode(BTN_PIN, INPUT_PULLUP);
  initMPU();

  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(SCREEN_W, SCREEN_H);
  tft.setRotation(0);

  randomSeed(esp_random());
  for (int i = 0; i < 12; i++) g_orbs[i] = { (float)random(12, 228), (float)random(12, 210), 0.25f + random(0, 6) / 10.0f, (uint8_t)random(1, 3), 20, 50 };
  for (int i = 0; i < MAX_ACTORS; i++) g_actors[i].active = false;
  spawnActor(1); // 粉色派大星
  spawnActor(0); // 无网海绵宝宝
  spawnActor(5); // 魔鬼鱼

  WiFi.mode(WIFI_AP); WiFi.softAP(AP_SSID, AP_PASS); delay(100);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  setupRoutes();
  g_redraw = true;
}

void loop() {
  server.handleClient();
  unsigned long now = millis();

  // 实体按键（GPIO 1）：短按切换下一个模式
  if (digitalRead(BTN_PIN) == LOW && now - g_lastBtn > 320) {
    g_lastBtn = now;
    g_mode = (g_mode + 1) % 5;
    g_redraw = true;
  }

  if (now - g_lastMpu >= 65) { g_lastMpu = now; readMPU(); }
  if (g_pomoRun && now - g_lastPomoTick >= 1000) { g_lastPomoTick = now; if (g_pomoSec > 0) g_pomoSec--; else g_pomoRun = false; }
  if (g_sleep) return;

  if (g_redraw) {
    g_redraw = false; g_prevMin = -1; g_prevPomoSec = -1; g_prevScore = -1;
    tft.fillScreen(C_BG);
    if (g_mode == 0) { drawSeaweed(192, 226); drawSeaweed(40, 228); }
    else if (g_mode == 1) drawSeaweed(206, 232);
  }

  if (now - g_lastFrame >= 40) {
    g_lastFrame = now; g_t += 0.04f;
    if (g_mode == 0) stepBikini();
    else if (g_mode == 1) stepCatchGame();
    else if (g_mode == 2) stepFireworks();
    else if (g_mode == 3) stepPomodoro();
    else if (g_mode == 4) stepClock();
  }
}
