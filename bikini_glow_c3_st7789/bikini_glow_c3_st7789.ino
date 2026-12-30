/*
 * ESP32-C3 SuperMini + 1.54" ST7789 (240x240, 8针) + MPU6050 + 实体按键
 * BikiniGlow V2 — 双缓冲零频闪 + 实心微光填充 + 全角色动作 + 星空/太空/翻页时钟
 *
 * 本版更新：
 *   1. 全屏双缓冲 (GFXcanvas16 240x240)：彻底消除物体重叠频闪与擦除闪烁
 *   2. 实心深海微光填充 + 荧光描边：告别“透明线稿”，角色/鱼/组件清晰饱满
 *   3. 全角色与鱼类动态动作：摇尾摆鳍、摆手迈腿、眨眼、触手波浪、水母呼吸伸缩、河豚鼓气
 *   4. 实体按键可靠防抖切换（按下即切 + 顶部模式提示条）
 *   5. 新增「星空模式」「太空模式」，时钟升级为「翻页时钟」（带翻页动画），移除番茄钟
 */

#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <math.h>
#include <sys/time.h>

// ===== 硬件引脚（严格对应接线图 fishtank-v2-wiring-v2.jpg）=====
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

Adafruit_ST7789 tft = Adafruit_ST7789(&SPI, TFT_CS, TFT_DC, TFT_RST);
GFXcanvas16* fb = nullptr;   // 全屏双缓冲帧缓存，零频闪核心
WebServer server(80);

Preferences prefs;
// 棱镜显示方向：默认垂直镜像适配 45° 分光棱镜鱼缸，可在手机 WebUI 实时微调并断电记忆
volatile int g_rot = 0;        // 0:0° 1:90° 2:180° 3:270°
volatile bool g_flipX = false; // 水平镜像
volatile bool g_flipY = true;  // 垂直镜像

// ===== 颜色工具 =====
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}

inline uint16_t blend565(uint16_t a, uint16_t b, uint8_t alpha) {
  uint16_t ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
  uint16_t br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
  uint16_t r = (ar * (255 - alpha) + br * alpha) >> 8;
  uint16_t g = (ag * (255 - alpha) + bg * alpha) >> 8;
  uint16_t bl = (ab * (255 - alpha) + bb * alpha) >> 8;
  return (r << 11) | (g << 5) | bl;
}

// ===== 调色板 =====
const uint16_t C_BLACK    = 0x0000;          // 纯黑=全息棱镜完全透明
const uint16_t C_BG       = 0x0000;
const uint16_t C_BG_TOP   = rgb(2, 8, 22);
const uint16_t C_BG_BOT   = rgb(8, 24, 48);
const uint16_t C_SAND     = rgb(12, 30, 48);
const uint16_t C_SAND_HI  = rgb(32, 92, 118);

const uint16_t C_CYAN     = rgb(34, 211, 238);
const uint16_t C_TEAL     = rgb(45, 200, 178);
const uint16_t C_TEAL_DK  = rgb(16, 62, 62);
const uint16_t C_ORB      = rgb(95, 235, 220);
const uint16_t C_PURPLE   = rgb(139, 142, 255);
const uint16_t C_PURP_DK  = rgb(42, 38, 96);
const uint16_t C_SPONGE   = rgb(253, 224, 71);
const uint16_t C_SP_DK    = rgb(88, 72, 16);
const uint16_t C_BROWN    = rgb(160, 102, 48);
const uint16_t C_PAT      = rgb(255, 130, 185);
const uint16_t C_PAT_DK   = rgb(98, 38, 68);
const uint16_t C_LIME     = rgb(118, 238, 162);
const uint16_t C_LIME_DK  = rgb(32, 88, 56);
const uint16_t C_CORAL    = rgb(251, 113, 133);
const uint16_t C_CORAL_DK = rgb(94, 30, 44);
const uint16_t C_PINK     = rgb(244, 114, 182);
const uint16_t C_PINK_DK  = rgb(88, 32, 68);
const uint16_t C_GOLD     = rgb(253, 224, 71);
const uint16_t C_GOLD_DK  = rgb(84, 66, 16);
const uint16_t C_BLUE     = rgb(96, 165, 250);
const uint16_t C_BLUE_DK  = rgb(26, 56, 108);
const uint16_t C_GREEN    = rgb(74, 222, 128);
const uint16_t C_GREEN_DK = rgb(20, 74, 44);
const uint16_t C_ORANGE   = rgb(251, 146, 60);
const uint16_t C_WHITE    = 0xFFFF;
const uint16_t C_SLATE    = rgb(148, 163, 184);
const uint16_t C_CARD     = rgb(22, 30, 46);
const uint16_t C_CARD_HI  = rgb(44, 58, 86);
const uint16_t C_CARD_AMB = rgb(34, 22, 14);
const uint16_t C_CARD_AB  = rgb(88, 52, 24);

const uint16_t FW_COLORS[6] = { C_CYAN, C_PURPLE, C_PINK, C_GOLD, C_GREEN, C_WHITE };

// ===== 7 个纯净模式 =====
// 0: 比奇堡   1: 抓水母   2: 烟花   3: 星空   4: 太空   5: 翻页时钟
#define NUM_MODES 7
const char* MODE_NAMES[NUM_MODES] = {
  "BIKINI BOTTOM", "CATCH JELLY", "FIREWORKS", "STARRY SKY", "SPACE", "FLIP CLOCK", "MEDIA"
};

volatile int g_mode = 0, g_fwType = 0, g_clkTheme = 0, g_bri = 235;
volatile bool g_mpuOk = false, g_sleep = false, g_autoFlipSleep = false;
unsigned long g_toastUntil = 0;

float g_tiltX = 0.0f, g_tiltY = 0.0f, g_tempC = 26.0f;
unsigned long g_lastShake = 0, g_lastMpu = 0;

// 按钮消抖边沿状态
int g_btnLastReading = HIGH;
int g_btnStableState = HIGH;
unsigned long g_btnLastChange = 0;

// 抓水母小游戏状态
float g_sbX = 104.0f, g_sbY = 160.0f;
int g_score = 0, g_swingTimer = 0;

// 翻页时钟状态
int g_prevHour = -1, g_prevMin = -1;
int g_dispHour = 12, g_dispMin = 0;
int g_fromHour = 12, g_fromMin = 0;
float g_flipH = 1.0f, g_flipM = 1.0f;  // 0->1 翻页动画进度

// ===== 实体结构 =====
struct Actor {
  bool active;
  uint8_t type;
  float x, y, vx, phase;
};

struct Orb {
  float x, y, spd;
  uint8_t r;
};

struct Jelly {
  float x, y, vx, vy, ph;
  uint16_t col, fillCol;
  bool gold;
};

struct Rocket {
  float x, y, ty, vy;
  uint16_t col;
  uint8_t type;
  bool active;
};

struct Spark {
  float x, y, vx, vy, g;
  uint16_t col;
  int life, maxL;
  bool active;
};

struct Star {
  float x, y, phase, speed;
  uint8_t size, depth;
  uint16_t col;
};

struct Meteor {
  bool active;
  float x, y, vx, vy;
  int life, maxL;
};

#define MAX_ACTORS 5
Actor g_actors[MAX_ACTORS];
unsigned long g_nextSpawnMs = 0;

Orb g_orbs[14];
Jelly g_sceneJ[2] = {
  { 84, 108, 0, 0, 0.4f, C_PURPLE, C_PURP_DK, false },
  { 166, 134, 0, 0, 2.2f, C_CYAN, rgb(12, 62, 82), false }
};
Jelly g_gameJ[4] = {
  { 36, 48, 1.05f, 0.50f, 0.0f, C_PURPLE, C_PURP_DK, false },
  { 96, 86, -0.95f, 0.55f, 1.4f, C_CYAN, rgb(12, 62, 82), false },
  { 156, 54, 1.10f, -0.50f, 2.8f, C_PURPLE, C_PURP_DK, false },
  { 204, 92, -0.85f, -0.45f, 4.1f, C_GOLD, C_GOLD_DK, true }
};

Rocket g_rock[3];
Spark g_spk[110];

#define NUM_STARS 56
Star g_stars[NUM_STARS];
Meteor g_meteor[2];
unsigned long g_nextMeteorMs = 0;

// 太空模式对象
float g_astroX = 112.0f, g_astroY = 126.0f;
float g_ufoX = -30.0f;

unsigned long g_lastFrame = 0, g_lastFw = 0;
float g_t = 0.0f;

// ===== 辅助绘图：渐变背景（写入帧缓存）=====
void fillVertGrad(uint16_t topCol, uint16_t botCol) {
  uint16_t* buf = fb->getBuffer();
  uint16_t tr = (topCol >> 11) & 0x1F, tg = (topCol >> 5) & 0x3F, tb = topCol & 0x1F;
  uint16_t br = (botCol >> 11) & 0x1F, bg = (botCol >> 5) & 0x3F, bb = botCol & 0x1F;
  // 每 4 行算一次颜色，ESP32-C3 速度极快
  for (int y = 0; y < SCREEN_H; y++) {
    int a = (y * 255) / (SCREEN_H - 1);
    uint16_t r = (tr * (255 - a) + br * a) >> 8;
    uint16_t g = (tg * (255 - a) + bg * a) >> 8;
    uint16_t bl = (tb * (255 - a) + bb * a) >> 8;
    uint16_t col = (r << 11) | (g << 5) | bl;
    int off = y * SCREEN_W;
    for (int x = 0; x < SCREEN_W; x++) buf[off + x] = col;
  }
}

void saveDispPrefs() {
  prefs.begin("bglow", false);
  prefs.putInt("rot", g_rot);
  prefs.putBool("fx", g_flipX);
  prefs.putBool("fy", g_flipY);
  prefs.end();
}

void pushFrame() {
  uint16_t* buf = fb->getBuffer();
  tft.startWrite();
  tft.setAddrWindow(0, 0, SCREEN_W, SCREEN_H);
  if (!g_flipX && !g_flipY) {
    tft.writePixels(buf, (uint32_t)SCREEN_W * SCREEN_H);
  } else {
    uint16_t row[SCREEN_W];
    for (int y = 0; y < SCREEN_H; y++) {
      int sy = g_flipY ? (SCREEN_H - 1 - y) : y;
      const uint16_t* srow = buf + sy * SCREEN_W;
      if (g_flipX) {
        for (int x = 0; x < SCREEN_W; x++) row[x] = srow[SCREEN_W - 1 - x];
      } else {
        memcpy(row, srow, SCREEN_W * sizeof(uint16_t));
      }
      tft.writePixels(row, SCREEN_W);
    }
  }
  tft.endWrite();
}

void switchMode(int m) {
  g_mode = ((m % NUM_MODES) + NUM_MODES) % NUM_MODES;
  g_toastUntil = millis() + 1150;
  if (g_mode == 5) {
    // 进入时钟立即刷新显示值
    time_t tn = time(nullptr);
    struct tm* ti = localtime(&tn);
    g_dispHour = ti->tm_hour;
    g_dispMin = ti->tm_min;
    g_fromHour = g_dispHour;
    g_fromMin = g_dispMin;
    g_prevHour = g_dispHour;
    g_prevMin = g_dispMin;
    g_flipH = 1.0f;
    g_flipM = 1.0f;
  }
}

void drawToast() {
  if (millis() >= g_toastUntil) return;
  const char* name = MODE_NAMES[g_mode];
  int len = strlen(name);
  int w = len * 6 + 20;
  int x = (SCREEN_W - w) / 2;
  fb->fillRoundRect(x, 8, w, 20, 10, rgb(12, 22, 42));
  fb->drawRoundRect(x, 8, w, 20, 10, C_CYAN);
  fb->setTextSize(1);
  fb->setTextColor(C_WHITE);
  fb->setCursor(x + 10, 14);
  fb->print(name);
}

// ===== MPU6050 =====
void initMPU() {
  Wire.begin(MPU_SDA, MPU_SCL);
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);
  g_mpuOk = (Wire.endTransmission() == 0);
}

void launchFw(int tx, int ty, uint8_t forced);

void readMPU() {
  if (!g_mpuOk) return;
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return;
  if (Wire.requestFrom(MPU_ADDR, 8, true) != 8) return;
  int16_t ax = (Wire.read() << 8) | Wire.read();
  int16_t ay = (Wire.read() << 8) | Wire.read();
  int16_t az = (Wire.read() << 8) | Wire.read();
  int16_t rt = (Wire.read() << 8) | Wire.read();

  float gfx = ax / 16384.0f, gfy = ay / 16384.0f, gfz = az / 16384.0f;
  // 按屏幕旋转角度 g_rot 与镜像 g_flipX / g_flipY 同步变换重力方向，确保和棱镜画面完全一致！
  float rx = gfx, ry = gfy;
  if (g_rot == 1)      { rx =  gfy; ry = -gfx; }
  else if (g_rot == 2) { rx = -gfx; ry = -gfy; }
  else if (g_rot == 3) { rx = -gfy; ry =  gfx; }
  if (g_flipX) rx = -rx;
  if (g_flipY) ry = -ry;

  g_tiltX = g_tiltX * 0.72f + constrain(rx * 1.6f, -1.0f, 1.0f) * 0.28f;
  g_tiltY = g_tiltY * 0.72f + constrain(ry * 1.6f, -1.0f, 1.0f) * 0.28f;
  g_tempC = g_tempC * 0.9f + (rt / 340.0f + 36.53f) * 0.1f;

  if (g_autoFlipSleep) {
    bool down = (gfz < -0.78f);
    if (down != g_sleep) {
      g_sleep = down;
      analogWrite(TFT_BLK, g_sleep ? 0 : g_bri);
    }
  }

  float mag = sqrtf(gfx * gfx + gfy * gfy + gfz * gfz);
  if (mag > 2.0f && millis() - g_lastShake > 850) {
    g_lastShake = millis();
    if (g_mode == 0) {
      spawnActor(-1);
    } else if (g_mode == 1) {
      g_swingTimer = 14;
    } else if (g_mode == 2) {
      launchFw(60, 72, g_fwType);
      launchFw(120, 52, g_fwType);
      launchFw(180, 74, g_fwType);
    } else if (g_mode == 3) {
      for (int i = 0; i < 2; i++) {
        g_meteor[i] = { true, (float)random(130, 236), (float)random(10, 68), -5.8f, 3.3f, 22, 22 };
      }
    } else if (g_mode == 4) {
      g_astroX = constrain(g_astroX + (random(0, 2) ? 26.0f : -26.0f), 44.0f, 196.0f);
      g_astroY = constrain(g_astroY - 18.0f, 68.0f, 184.0f);
    }
  }
}

// ===== 实体化微光角色绘制（带填充 + 动画）=====
void drawSeaweed(int bx, int by, int h, float phase) {
  int sway = (int)(sinf(g_t * 1.6f + phase) * 7.0f + g_tiltX * 14.0f);
  int x1 = bx + sway / 2;
  int y1 = by - h / 2;
  int x2 = bx + sway;
  int y2 = by - h;
  // 粗一点的双线海草更有存在感
  fb->drawLine(bx - 1, by, x1 - 1, y1, C_TEAL_DK);
  fb->drawLine(bx, by, x1, y1, C_TEAL);
  fb->drawLine(bx + 1, by, x1 + 1, y1, C_TEAL_DK);
  fb->drawLine(x1 - 1, y1, x2 - 1, y2, C_TEAL_DK);
  fb->drawLine(x1, y1, x2, y2, C_TEAL);
  fb->fillCircle(x2, y2, 2, C_TEAL);
}

void drawSeabed() {
  // 纯黑透明背景：只画荧光海床轮廓线，让画面悬浮在棱镜中
  int prevH = 214;
  for (int x = 0; x < SCREEN_W; x += 6) {
    int h = 212 + (int)(sinf(x * 0.045f) * 5.0f + cosf(x * 0.09f) * 3.0f);
    if (x > 0) fb->drawLine(x - 6, prevH, x, h, C_SAND_HI);
    prevH = h;
  }
  // 几簇随水波摇曳的海草
  drawSeaweed(26, 220, 48, 0.2f);
  drawSeaweed(40, 222, 62, 0.9f);
  drawSeaweed(192, 220, 56, 1.7f);
  drawSeaweed(208, 222, 42, 2.5f);
}

void drawSpongeBob(int x, int y, int dir, bool withNet, bool swing, float anim) {
  int bob = (int)(sinf(anim * 4.5f) * 2.5f);
  int step = (int)(sinf(anim * 5.5f) * 4.0f);
  int armSwing = (int)(sinf(anim * 5.0f) * 5.0f);
  bool blink = (fmodf(anim, 3.8f) > 3.62f);
  y += bob;

  // 腿 + 鞋子（迈步）
  fb->drawLine(x - 6, y + 14, x - 6 + step, y + 23, C_SPONGE);
  fb->drawLine(x + 6, y + 14, x + 6 - step, y + 23, C_SPONGE);
  fb->fillRoundRect(x - 10 + step, y + 22, 8, 5, 2, rgb(32, 32, 42));
  fb->drawRoundRect(x - 10 + step, y + 22, 8, 5, 2, C_CYAN);
  fb->fillRoundRect(x + 3 - step, y + 22, 8, 5, 2, rgb(32, 32, 42));
  fb->drawRoundRect(x + 3 - step, y + 22, 8, 5, 2, C_CYAN);

  // 身体（实心暗黄填充 + 亮黄描边）
  fb->fillRoundRect(x - 14, y - 18, 28, 26, 4, C_SP_DK);
  fb->drawRoundRect(x - 14, y - 18, 28, 26, 4, C_SPONGE);
  // 海绵孔
  fb->fillCircle(x - 9, y - 12, 2, rgb(125, 102, 22));
  fb->fillCircle(x + 10, y - 10, 2, rgb(125, 102, 22));
  fb->fillCircle(x - 9, y + 1, 1, rgb(125, 102, 22));
  fb->fillCircle(x + 9, y + 2, 1, rgb(125, 102, 22));

  // 白衬衫 + 棕色方裤 + 红领带
  fb->fillRect(x - 13, y + 6, 26, 5, rgb(215, 225, 240));
  fb->fillRect(x - 13, y + 11, 26, 5, C_BROWN);
  fb->drawRect(x - 13, y + 11, 26, 5, C_SPONGE);
  fb->fillTriangle(x - 2, y + 6, x + 2, y + 6, x, y + 15, C_CORAL);

  // 眼睛（会眨眼）
  if (blink) {
    fb->drawFastHLine(x - 8, y - 7, 7, C_WHITE);
    fb->drawFastHLine(x + 2, y - 7, 7, C_WHITE);
  } else {
    fb->fillCircle(x - 5, y - 7, 4, C_WHITE);
    fb->fillCircle(x + 5, y - 7, 4, C_WHITE);
    fb->fillCircle(x - 5 + dir, y - 7, 2, C_CYAN);
    fb->fillCircle(x + 5 + dir, y - 7, 2, C_CYAN);
    fb->drawPixel(x - 5 + dir, y - 7, C_BG);
    fb->drawPixel(x + 5 + dir, y - 7, C_BG);
  }
  // 鼻子 + 笑容 + 两颗大门牙
  fb->drawCircle(x + dir, y - 2, 2, C_SPONGE);
  fb->drawFastHLine(x - 5, y + 2, 10, C_SPONGE);
  fb->fillRect(x - 3, y + 3, 2, 3, C_WHITE);
  fb->fillRect(x + 1, y + 3, 2, 3, C_WHITE);

  // 手臂（摆动）
  fb->drawLine(x - 14, y, x - 21, y - 3 - armSwing, C_SPONGE);
  fb->fillCircle(x - 21, y - 3 - armSwing, 2, C_SPONGE);
  if (withNet) {
    int ny = swing ? -20 : -8 + (int)(sinf(anim * 4.0f) * 3.0f);
    fb->drawLine(x + 14, y, x + 31, y + ny, C_SPONGE);
    fb->fillCircle(x + 37, y + ny - 1, 8, rgb(14, 48, 66));
    fb->drawCircle(x + 37, y + ny - 1, 8, C_CYAN);
    fb->drawLine(x + 31, y + ny - 6, x + 43, y + ny + 4, C_CYAN);
    fb->drawLine(x + 31, y + ny + 4, x + 43, y + ny - 6, C_CYAN);
  } else {
    fb->drawLine(x + 14, y, x + 21, y - 3 + armSwing, C_SPONGE);
    fb->fillCircle(x + 21, y - 3 + armSwing, 2, C_SPONGE);
  }
}

void drawPatrick(int x, int y, float anim) {
  int bob = (int)(sinf(anim * 4.0f + 0.8f) * 3.0f);
  int wave = (int)(sinf(anim * 5.2f) * 6.0f);
  int step = (int)(sinf(anim * 4.8f) * 3.0f);
  bool blink = (fmodf(anim + 1.2f, 4.2f) > 4.0f);
  y += bob;

  // 实心粉色星体（先填充三角形再描边，不透明！）
  fb->fillTriangle(x, y - 24, x - 9, y - 2, x + 9, y - 2, C_PAT_DK);
  fb->fillTriangle(x - 9, y - 2, x + 9, y - 2, x, y + 14, C_PAT_DK);
  fb->fillTriangle(x - 8, y - 3, x - 20, y + 3 - wave, x - 10, y + 11, C_PAT_DK);
  fb->fillTriangle(x + 8, y - 3, x + 20, y + 3 + wave, x + 10, y + 11, C_PAT_DK);
  fb->fillTriangle(x - 10, y + 11, x - 11 + step, y + 24, x - 2, y + 17, C_PAT_DK);
  fb->fillTriangle(x + 10, y + 11, x + 11 - step, y + 24, x + 2, y + 17, C_PAT_DK);

  // 亮粉色荧光轮廓
  fb->drawLine(x, y - 24, x - 9, y - 2, C_PAT);
  fb->drawLine(x, y - 24, x + 9, y - 2, C_PAT);
  fb->drawLine(x - 9, y - 2, x - 20, y + 3 - wave, C_PAT);
  fb->drawLine(x + 9, y - 2, x + 20, y + 3 + wave, C_PAT);
  fb->drawLine(x - 20, y + 3 - wave, x - 10, y + 11, C_PAT);
  fb->drawLine(x + 20, y + 3 + wave, x + 10, y + 11, C_PAT);
  fb->drawLine(x - 10, y + 11, x - 11 + step, y + 24, C_PAT);
  fb->drawLine(x + 10, y + 11, x + 11 - step, y + 24, C_PAT);
  fb->drawLine(x - 11 + step, y + 24, x - 2, y + 17, C_PAT);
  fb->drawLine(x + 11 - step, y + 24, x + 2, y + 17, C_PAT);

  // 荧光绿花裤衩 + 紫点
  fb->fillRect(x - 10, y + 11, 20, 7, C_LIME_DK);
  fb->drawRect(x - 10, y + 11, 20, 7, C_LIME);
  fb->fillCircle(x - 5, y + 14, 2, C_PURPLE);
  fb->fillCircle(x + 5, y + 15, 2, C_PURPLE);

  // 眼睛 + 眉毛 + 嘴巴
  if (blink) {
    fb->drawFastHLine(x - 6, y - 8, 5, C_WHITE);
    fb->drawFastHLine(x + 1, y - 8, 5, C_WHITE);
  } else {
    fb->fillCircle(x - 3, y - 8, 3, C_WHITE);
    fb->fillCircle(x + 3, y - 8, 3, C_WHITE);
    fb->fillCircle(x - 3, y - 8, 1, C_BG);
    fb->fillCircle(x + 3, y - 8, 1, C_BG);
  }
  fb->drawFastHLine(x - 6, y - 13, 4, C_PAT);
  fb->drawFastHLine(x + 2, y - 13, 4, C_PAT);
  fb->drawFastHLine(x - 4, y - 1, 8, C_PAT);
}

void drawJelly(int x, int y, uint16_t col, uint16_t fillCol, float anim) {
  float pulse = sinf(anim * 3.8f);
  int rx = 9 + (int)(pulse * 2.0f);
  int ry = 7 - (int)(pulse * 1.5f);

  // 波动触手（3条波浪线）
  for (int t = -1; t <= 1; t++) {
    int bx = x + t * 5;
    int w1 = (int)(sinf(anim * 4.5f + t * 1.3f) * 3.0f);
    int w2 = (int)(sinf(anim * 4.5f + t * 1.3f + 1.6f) * 4.0f);
    fb->drawLine(bx, y + 1, bx + w1, y + 9, col);
    fb->drawLine(bx + w1, y + 9, bx + w2, y + 18, col);
  }
  // 伞帽（实心微光半圆，不再透明！）
  fb->fillEllipse(x, y, rx, ry, fillCol);
  fb->drawEllipse(x, y, rx, ry, col);
  // 遮掉下半部边缘形成平底伞帽
  fb->fillRect(x - rx - 1, y + 1, rx * 2 + 3, ry + 1, fillCol);
  // 实际上半圆高光 + 底部亮边
  fb->fillRect(x - rx, y + 1, rx * 2 + 1, 1, col);
  // 重新补一条轻盈波浪底边
  for (int i = -rx; i <= rx; i += 2) {
    int off = (i % 4 == 0) ? 1 : 2;
    fb->drawPixel(x + i, y + off, col);
  }
  // 擦除多余下半矩形改成柔和阴影
  fb->fillRect(x - rx - 1, y + 3, rx * 2 + 3, ry - 1, C_BG);
  // 重画触手在前面
  for (int t = -1; t <= 1; t++) {
    int bx = x + t * 5;
    int w1 = (int)(sinf(anim * 4.5f + t * 1.3f) * 3.0f);
    int w2 = (int)(sinf(anim * 4.5f + t * 1.3f + 1.6f) * 4.0f);
    fb->drawLine(bx, y + 2, bx + w1, y + 10, col);
    fb->drawLine(bx + w1, y + 10, bx + w2, y + 19, col);
  }
  fb->fillCircle(x - 3, y - 3, 1, C_WHITE);
}

// 简洁不破坏背景的实心半圆水母（专供抓水母/比奇堡双缓冲叠加）
void drawJellyClean(int x, int y, uint16_t col, uint16_t fillCol, float anim) {
  float pulse = sinf(anim * 4.0f);
  int rx = 9 + (int)(pulse * 2.0f);
  int ry = 7 - (int)(pulse * 1.5f);

  // 波浪触手（先画）
  for (int t = -1; t <= 1; t++) {
    int bx = x + t * 5;
    int w1 = (int)(sinf(anim * 4.8f + t * 1.2f) * 3.0f);
    int w2 = (int)(sinf(anim * 4.8f + t * 1.2f + 1.5f) * 4.0f);
    fb->drawLine(bx, y + 1, bx + w1, y + 9, col);
    fb->drawLine(bx + w1, y + 9, bx + w2, y + 18, col);
  }
  // 上半椭圆（逐扫描行填充，100% 透明底不盖背景！）
  for (int dy = -ry; dy <= 0; dy++) {
    float frac = 1.0f - (float)(dy * dy) / (float)(ry * ry + 0.01f);
    int hw = (int)(rx * sqrtf(max(0.0f, frac)));
    fb->drawFastHLine(x - hw, y + dy, hw * 2 + 1, fillCol);
    fb->drawPixel(x - hw, y + dy, col);
    fb->drawPixel(x + hw, y + dy, col);
  }
  fb->drawFastHLine(x - rx, y, rx * 2 + 1, col);
  fb->drawFastHLine(x - rx + 2, y - ry + 1, max(1, (rx - 2) * 2), col);
  fb->fillCircle(x - 3, y - 3, 1, C_WHITE);
}

void spawnActor(int forcedType) {
  int slot = -1;
  for (int i = 0; i < MAX_ACTORS; i++) if (!g_actors[i].active) { slot = i; break; }
  if (slot < 0) return;

  uint8_t tp = (forcedType >= 0) ? forcedType : random(0, 12);
  bool left = (random(0, 2) == 0);
  float y = random(56, 158);
  float vx = (left ? 1.0f : -1.0f) * (0.55f + random(0, 60) / 100.0f);
  if (tp <= 3) { y = 178; vx = (left ? 0.52f : -0.52f); }
  else if (tp == 4) { y = 200; vx = (left ? 0.36f : -0.36f); }
  else if (tp == 5 || tp == 9) { y = random(48, 98); vx = (left ? 0.85f : -0.85f); }
  else if (tp == 11) { y = random(82, 152); vx = (left ? 0.35f : -0.35f); }

  g_actors[slot] = { true, tp, left ? -28.0f : 268.0f, y, vx, (float)random(0, 628) / 100.0f };
}

void drawActor(int x, int y, uint8_t tp, int dir, float anim) {
  switch (tp) {
    case 0: drawSpongeBob(x, y, dir, false, false, anim); break;
    case 1: drawPatrick(x, y, anim); break;
    case 2: { // 章鱼哥：触手扭动 + 身体微晃
      int bob = (int)(sinf(anim * 3.0f) * 2.0f);
      y += bob;
      fb->fillRoundRect(x - 10, y - 24, 20, 20, 9, C_TEAL_DK);
      fb->drawRoundRect(x - 10, y - 24, 20, 20, 9, C_TEAL);
      fb->fillRoundRect(x - 6, y + 3, 12, 10, 2, C_GOLD_DK);
      fb->drawRoundRect(x - 6, y + 3, 12, 10, 2, C_GOLD);
      fb->fillRoundRect(x - 3, y - 10, 6, 11, 2, C_TEAL_DK);
      fb->drawRoundRect(x - 3, y - 10, 6, 11, 2, C_TEAL);
      fb->fillCircle(x - 4, y - 14, 2, C_WHITE);
      fb->fillCircle(x + 4, y - 14, 2, C_WHITE);
      fb->drawPixel(x - 4 + dir, y - 14, C_BG);
      fb->drawPixel(x + 4 + dir, y - 14, C_BG);
      fb->drawFastHLine(x - 6, y - 16, 12, C_TEAL);
      // 4 条扭动触手
      for (int i = -2; i <= 2; i += 2) {
        int wig = (int)(sinf(anim * 5.0f + i) * 3.0f);
        fb->drawLine(x + i * 2, y + 13, x + i * 2 + wig, y + 23, C_TEAL);
      }
      break;
    }
    case 3: { // 蟹老板：大钳子开合 + 腿部交替
      int bob = (int)(sinf(anim * 4.5f) * 2.0f);
      int claw = (int)(sinf(anim * 6.0f) * 3.0f);
      int leg = (int)(sinf(anim * 6.5f) * 3.0f);
      y += bob;
      fb->fillRoundRect(x - 12, y - 6, 24, 16, 6, C_CORAL_DK);
      fb->drawRoundRect(x - 12, y - 6, 24, 16, 6, C_CORAL);
      fb->drawLine(x - 5, y - 6, x - 6, y - 17, C_CORAL);
      fb->drawLine(x + 5, y - 6, x + 6, y - 17, C_CORAL);
      fb->fillCircle(x - 6, y - 18, 2, C_WHITE);
      fb->fillCircle(x + 6, y - 18, 2, C_WHITE);
      fb->drawPixel(x - 6, y - 18, C_BG);
      fb->drawPixel(x + 6, y - 18, C_BG);
      // 大钳子上下开合
      fb->fillCircle(x - 18, y - 7 + claw, 5, C_CORAL_DK);
      fb->drawCircle(x - 18, y - 7 + claw, 5, C_CORAL);
      fb->fillCircle(x + 18, y - 7 - claw, 5, C_CORAL_DK);
      fb->drawCircle(x + 18, y - 7 - claw, 5, C_CORAL);
      fb->drawFastHLine(x - 11, y + 6, 22, C_CYAN);
      fb->drawLine(x - 7, y + 10, x - 7 + leg, y + 20, C_CORAL);
      fb->drawLine(x + 7, y + 10, x + 7 - leg, y + 20, C_CORAL);
      break;
    }
    case 4: { // 小蜗：外壳轻弹 + 触角晃动
      int sway = (int)(sinf(anim * 3.2f) * 2.0f);
      fb->fillCircle(x - dir * 3, y - 4, 10, C_PINK_DK);
      fb->drawCircle(x - dir * 3, y - 4, 10, C_PINK);
      fb->drawCircle(x - dir * 3, y - 4, 6, C_PINK);
      fb->drawCircle(x - dir * 3, y - 4, 2, C_PINK);
      fb->fillRoundRect(x - 13, y + 4, 26, 4, 2, rgb(18, 62, 76));
      fb->drawFastHLine(x - 13, y + 6, 26, C_CYAN);
      fb->drawLine(x + dir * 10, y + 4, x + dir * 13 + sway, y - 9, C_CYAN);
      fb->drawLine(x + dir * 6, y + 4, x + dir * 8 - sway, y - 10, C_CYAN);
      fb->fillCircle(x + dir * 13 + sway, y - 10, 2, C_WHITE);
      fb->fillCircle(x + dir * 8 - sway, y - 11, 2, C_WHITE);
      break;
    }
    case 5: { // 魔鬼鱼：翅膀扇动 + 长尾摆动
      int flap = (int)(sinf(anim * 4.2f) * 7.0f);
      int tail = (int)(sinf(anim * 4.2f + 1.0f) * 5.0f);
      fb->fillTriangle(x + dir * 20, y, x - dir * 15, y - 10 + flap, x - dir * 15, y + 8 - flap / 2, rgb(14, 58, 76));
      fb->drawTriangle(x + dir * 20, y, x - dir * 15, y - 10 + flap, x - dir * 15, y + 8 - flap / 2, C_CYAN);
      fb->drawLine(x - dir * 15, y, x - dir * 28, y + tail, C_CYAN);
      fb->fillCircle(x + dir * 10, y - 2, 1, C_WHITE);
      break;
    }
    case 6: { // 热带圆鱼：摇尾 + 摆鳍
      int wag = (int)(sinf(anim * 9.0f) * 4.0f);
      fb->fillTriangle(x - dir * 10, y, x - dir * 18, y - 5 + wag, x - dir * 18, y + 5 + wag, rgb(14, 62, 82));
      fb->drawTriangle(x - dir * 10, y, x - dir * 18, y - 5 + wag, x - dir * 18, y + 5 + wag, C_CYAN);
      fb->fillRoundRect(x - 10, y - 5, 20, 11, 5, rgb(14, 68, 88));
      fb->drawRoundRect(x - 10, y - 5, 20, 11, 5, C_CYAN);
      fb->drawFastVLine(x, y - 4, 9, C_GOLD);
      fb->fillCircle(x + dir * 5, y - 1, 1, C_WHITE);
      break;
    }
    case 7: { // 灯笼鱼：摇尾 + 发光灯笼闪烁摆动
      int wag = (int)(sinf(anim * 7.5f) * 4.0f);
      int lure = (int)(sinf(anim * 4.0f) * 2.0f);
      int gR = (sinf(anim * 6.0f) > 0.2f) ? 3 : 2;
      fb->fillTriangle(x - dir * 8, y, x - dir * 16, y - 5 + wag, x - dir * 16, y + 5 + wag, C_PURP_DK);
      fb->drawTriangle(x - dir * 8, y, x - dir * 16, y - 5 + wag, x - dir * 16, y + 5 + wag, C_PURPLE);
      fb->fillCircle(x, y, 8, C_PURP_DK);
      fb->drawCircle(x, y, 8, C_PURPLE);
      fb->drawLine(x + dir * 5, y - 7, x + dir * 14, y - 12 + lure, C_PURPLE);
      fb->fillCircle(x + dir * 15, y - 9 + lure, gR, C_GOLD);
      fb->fillCircle(x + dir * 4, y - 2, 1, C_WHITE);
      break;
    }
    case 8: { // 河豚：周期性鼓气缩气
      int puff = 8 + (int)((sinf(anim * 2.5f) * 0.5f + 0.5f) * 3.5f);
      fb->fillCircle(x, y, puff, C_GOLD_DK);
      fb->drawCircle(x, y, puff, C_GOLD);
      fb->drawFastHLine(x - puff - 3, y, 3, C_GOLD);
      fb->drawFastHLine(x + puff, y, 3, C_GOLD);
      fb->drawFastVLine(x, y - puff - 3, 3, C_GOLD);
      fb->drawFastVLine(x, y + puff, 3, C_GOLD);
      fb->fillCircle(x + dir * 3, y - 2, 2, C_WHITE);
      fb->drawPixel(x + dir * 4, y - 2, C_BG);
      break;
    }
    case 9: { // 小鲨鱼：有力摆尾
      int wag = (int)(sinf(anim * 8.0f) * 5.0f);
      fb->fillTriangle(x, y - 4, x - dir * 5, y - 13, x - dir * 9, y - 3, C_BLUE_DK);
      fb->drawTriangle(x, y - 4, x - dir * 5, y - 13, x - dir * 9, y - 3, C_BLUE);
      fb->fillTriangle(x - dir * 16, y, x - dir * 24, y - 7 + wag, x - dir * 24, y + 7 + wag, C_BLUE_DK);
      fb->drawTriangle(x - dir * 16, y, x - dir * 24, y - 7 + wag, x - dir * 24, y + 7 + wag, C_BLUE);
      fb->fillTriangle(x + dir * 20, y, x - dir * 16, y - 7, x - dir * 16, y + 7, C_BLUE_DK);
      fb->drawTriangle(x + dir * 20, y, x - dir * 16, y - 7, x - dir * 16, y + 7, C_BLUE);
      fb->fillCircle(x + dir * 10, y - 2, 1, C_WHITE);
      break;
    }
    case 10: { // 神仙鱼：飘逸摆尾
      int wag = (int)(sinf(anim * 6.5f) * 4.0f);
      fb->fillTriangle(x - dir * 4, y, x - dir * 14, y - 4 + wag, x - dir * 14, y + 4 + wag, C_PINK_DK);
      fb->drawTriangle(x - dir * 4, y, x - dir * 14, y - 4 + wag, x - dir * 14, y + 4 + wag, C_PINK);
      fb->fillTriangle(x + dir * 11, y, x - dir * 4, y - 14, x - dir * 4, y + 14, C_PINK_DK);
      fb->drawTriangle(x + dir * 11, y, x - dir * 4, y - 14, x - dir * 4, y + 14, C_PINK);
      fb->drawFastVLine(x - dir * 1, y - 10, 20, C_WHITE);
      fb->fillCircle(x + dir * 5, y - 2, 1, C_WHITE);
      break;
    }
    case 11: { // 海马：上下漂浮 + 卷尾摆动
      int wag = (int)(sinf(anim * 5.0f) * 3.0f);
      fb->fillCircle(x, y - 8, 4, C_GREEN_DK);
      fb->drawCircle(x, y - 8, 4, C_GREEN);
      fb->drawFastHLine(x + dir * 4, y - 8, 6, C_GREEN);
      fb->fillRoundRect(x - 3, y - 4, 6, 12, 3, C_GREEN_DK);
      fb->drawRoundRect(x - 3, y - 4, 6, 12, 3, C_GREEN);
      fb->drawCircle(x - dir * 2 + wag, y + 11, 3, C_GREEN);
      fb->drawPixel(x + dir * 2, y - 9, C_WHITE);
      break;
    }
  }
}

// ===== 模式 0：深海比奇堡 =====
void renderBikini() {
  fb->fillScreen(C_BLACK);
  drawSeabed();

  // 漂浮发光泡泡（随重力方向明显漂流）
  for (int i = 0; i < 14; i++) {
    Orb& o = g_orbs[i];
    o.y -= o.spd - g_tiltY * 0.45f;
    o.x += g_tiltX * 1.15f + sinf(g_t * 2.0f + i) * 0.15f;
    if (o.x < 4) o.x = 236;
    if (o.x > 236) o.x = 4;
    if (o.y < 6) { o.y = 216; o.x = random(12, 228); }
    fb->drawCircle((int)o.x, (int)o.y, o.r + 1, rgb(22, 88, 102));
    fb->fillCircle((int)o.x, (int)o.y, o.r, C_ORB);
  }

  // 随机 NPC & 深海鱼（全动作）
  if (millis() > g_nextSpawnMs) {
    spawnActor(-1);
    g_nextSpawnMs = millis() + random(1800, 3600);
  }
  for (int i = 0; i < MAX_ACTORS; i++) {
    Actor& a = g_actors[i];
    if (!a.active) continue;
    int dir = a.vx >= 0 ? 1 : -1;
    a.x += a.vx + g_tiltX * 0.85f;
    if (a.type > 4) a.y = constrain(a.y + g_tiltY * 0.55f, 32.0f, 188.0f);
    if (a.type != 4 && a.type > 3) a.y += sinf(g_t * 2.2f + a.phase) * 0.35f;
    if (a.x < -38 || a.x > 278) { a.active = false; continue; }
    drawActor((int)a.x, (int)a.y, a.type, dir, g_t + a.phase);
  }

  // 2 只漂浮水母
  for (int i = 0; i < 2; i++) {
    Jelly& j = g_sceneJ[i];
    int jx = constrain((int)(j.x + sinf(g_t * 1.1f + j.ph) * 16 + g_tiltX * 18), 22, 218);
    int jy = constrain((int)(j.y + sinf(g_t * 1.7f + i) * 10 + g_tiltY * 12), 26, 186);
    drawJellyClean(jx, jy, j.col, j.fillCol, g_t + j.ph);
  }
}

// ===== 模式 1：体感抓水母 =====
void renderCatchGame() {
  fb->fillScreen(C_BLACK);
  drawSeabed();

  g_sbX = constrain(g_sbX + g_tiltX * 4.0f, 22.0f, 182.0f);
  g_sbY = constrain(g_sbY + g_tiltY * 3.6f, 44.0f, 198.0f);
  bool sw = (g_swingTimer > 0);
  if (sw) g_swingTimer--;

  drawSpongeBob((int)g_sbX, (int)g_sbY, 1, true, sw, g_t * 1.3f);

  int netX = (int)g_sbX + 37;
  int netY = (int)g_sbY + (sw ? -20 : -8);
  int hitR = sw ? 38 : 26;

  for (int i = 0; i < 4; i++) {
    Jelly& j = g_gameJ[i];
    j.x += j.vx + g_tiltX * 0.45f;
    j.y += j.vy + g_tiltY * 0.35f;
    if (j.x < 20 || j.x > 220) j.vx = -j.vx;
    if (j.y < 32 || j.y > 184) j.vy = -j.vy;
    if (sqrtf((j.x - netX) * (j.x - netX) + (j.y - netY) * (j.y - netY)) < hitR) {
      g_score += j.gold ? 3 : 1;
      j.x = random(24, 216);
      j.y = random(34, 100);
      j.gold = (random(0, 4) == 0);
      j.col = j.gold ? C_GOLD : (random(0, 2) ? C_PURPLE : C_CYAN);
      j.fillCol = j.gold ? C_GOLD_DK : (j.col == C_PURPLE ? C_PURP_DK : rgb(12, 62, 82));
    }
    drawJellyClean((int)j.x, (int)j.y, j.col, j.fillCol, g_t + j.ph);
  }

  // 分数胶囊卡片（实心底板 + 亮边框）
  fb->fillRoundRect(6, 6, 108, 22, 8, rgb(12, 24, 44));
  fb->drawRoundRect(6, 6, 108, 22, 8, C_CYAN);
  fb->setTextSize(2);
  fb->setTextColor(C_CYAN);
  fb->setCursor(14, 10);
  fb->printf("PTS %d", g_score);
}

// ===== 模式 2：纯烟花 =====
void spawnSpark(float cx, float cy, float vx, float vy, uint16_t col, int life, float g) {
  for (int i = 0; i < 110; i++) if (!g_spk[i].active) {
    g_spk[i] = { cx, cy, vx, vy, g, col, life, life, true };
    return;
  }
}

void launchFw(int tx, int ty, uint8_t forced) {
  tx = constrain(tx, 24, 216);
  ty = constrain(ty, 30, 150);
  uint8_t tp = (forced == 0) ? random(1, 7) : forced;
  for (int i = 0; i < 3; i++) if (!g_rock[i].active) {
    g_rock[i] = { (float)tx, 236.0f, (float)ty, -5.8f, FW_COLORS[random(0, 6)], tp, true };
    return;
  }
}

void explodeFw(float cx, float cy, uint16_t col, uint8_t tp) {
  uint16_t alt = FW_COLORS[random(0, 6)];
  if (tp == 1) for (int i = 0; i < 24; i++) {
    float a = 2 * PI * i / 24, s = 1.6f + random(0, 18) / 10.0f;
    spawnSpark(cx, cy, cosf(a) * s, sinf(a) * s, (i % 4 == 0) ? C_WHITE : col, 30, 0.055f);
  } else if (tp == 2) {
    for (int i = 0; i < 18; i++) { float a = 2 * PI * i / 18; spawnSpark(cx, cy, cosf(a) * 2.7f, sinf(a) * 2.7f, col, 34, 0.04f); }
    for (int i = 0; i < 12; i++) { float a = 2 * PI * i / 12; spawnSpark(cx, cy, cosf(a) * 1.4f, sinf(a) * 1.4f, alt, 28, 0.035f); }
  } else if (tp == 3) for (int i = 0; i < 22; i++) {
    float a = 2 * PI * i / 22, s = 0.8f + random(0, 18) / 10.0f;
    spawnSpark(cx, cy, cosf(a) * s, sinf(a) * s - 0.4f, (i % 3 == 0) ? C_GOLD : col, 42, 0.08f);
  } else if (tp == 4) for (int i = 0; i < 26; i++) {
    float a = 2 * PI * i / 26;
    spawnSpark(cx, cy, 16 * powf(sinf(a), 3) * 0.16f, -(13 * cosf(a) - 5 * cosf(2 * a) - 2 * cosf(3 * a) - cosf(4 * a)) * 0.16f, (i % 5 == 0) ? C_WHITE : C_PINK, 36, 0.032f);
  } else if (tp == 5) for (int i = 0; i < 25; i++) {
    float a = 2 * PI * i / 25, sr = (i % 5 < 3) ? (1.2f + (i % 3) * 0.6f) : (2.4f - (i % 3) * 0.45f);
    spawnSpark(cx, cy, cosf(a - PI / 2) * sr, sinf(a - PI / 2) * sr, C_GOLD, 34, 0.038f);
  } else for (int i = 0; i < 26; i++) {
    float a = i * 0.55f, s = 0.5f + i * 0.08f;
    spawnSpark(cx, cy, cosf(a) * s, sinf(a) * s, (i % 3 == 0) ? alt : col, 36, 0.045f);
  }
}

void renderFireworks() {
  // 夜空轻微拖尾变暗而不是直接清黑，烟花更绚丽！
  uint16_t* buf = fb->getBuffer();
  for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
    if (buf[i]) buf[i] = blend565(buf[i], C_BLACK, 72);
  }

  if (millis() - g_lastFw > 1050) {
    g_lastFw = millis();
    launchFw(random(36, 204), random(36, 128), g_fwType);
  }

  for (int i = 0; i < 3; i++) {
    Rocket& r = g_rock[i];
    if (!r.active) continue;
    r.x = constrain(r.x + g_tiltX * 0.7f, 16.0f, 224.0f);
    r.y += r.vy;
    if (r.y <= r.ty) { r.active = false; explodeFw(r.x, r.y, r.col, r.type); continue; }
    fb->drawFastVLine((int)r.x, (int)r.y, 9, r.col);
    fb->fillCircle((int)r.x, (int)r.y, 2, C_WHITE);
  }

  for (int i = 0; i < 110; i++) {
    Spark& s = g_spk[i];
    if (!s.active) continue;
    s.x += s.vx;
    s.y += s.vy;
    s.vx += g_tiltX * 0.14f;
    s.vy += s.g + g_tiltY * 0.08f;
    s.vx *= 0.96f;
    s.vy *= 0.96f;
    if (--s.life <= 0 || s.x < 1 || s.x >= 238 || s.y < 1 || s.y >= 238) {
      s.active = false;
      continue;
    }
    uint16_t c = (s.life > s.maxL * 0.78f) ? C_WHITE : s.col;
    fb->fillCircle((int)s.x, (int)s.y, (s.life > s.maxL * 0.4f) ? 2 : 1, c);
  }
}

// ===== 模式 3：星空模式 =====
void initStars() {
  uint16_t starCols[4] = { C_WHITE, rgb(186, 230, 253), rgb(254, 240, 138), rgb(221, 214, 254) };
  for (int i = 0; i < NUM_STARS; i++) {
    g_stars[i] = {
      (float)random(4, 236),
      (float)random(4, 224),
      (float)random(0, 628) / 100.0f,
      1.6f + random(0, 28) / 10.0f,
      (uint8_t)((random(0, 6) == 0) ? 2 : 1),
      (uint8_t)random(1, 4),
      starCols[random(0, 4)]
    };
  }
}

void renderStarrySky() {
  // 纯黑背景在棱镜中完全透明，只留星辰弯月与流星悬浮
  fb->fillScreen(C_BLACK);

  // 闪烁星星（随 MPU6050 明显 3D 视差移动）
  for (int i = 0; i < NUM_STARS; i++) {
    Star& s = g_stars[i];
    int sx = (int)(s.x + g_tiltX * s.depth * 8.5f);
    int sy = (int)(s.y + g_tiltY * s.depth * 6.5f);
    sx = (sx + SCREEN_W) % SCREEN_W;
    sy = (sy + SCREEN_H) % SCREEN_H;
    float tw = sinf(g_t * s.speed + s.phase) * 0.5f + 0.5f;
    uint16_t c = blend565(rgb(18, 28, 62), s.col, (uint8_t)(80 + tw * 175));
    if (s.size == 2 && tw > 0.72f) {
      fb->drawFastHLine(sx - 2, sy, 5, c);
      fb->drawFastVLine(sx, sy - 2, 5, c);
    }
    fb->fillCircle(sx, sy, (tw > 0.85f && s.size == 2) ? 1 : 0, c);
    fb->drawPixel(sx, sy, c);
  }

  // 淡淡的星座连线
  uint16_t constCol = rgb(44, 72, 128);
  fb->drawLine(46, 82, 72, 74, constCol);
  fb->drawLine(72, 74, 96, 86, constCol);
  fb->drawLine(96, 86, 120, 70, constCol);
  fb->fillCircle(46, 82, 2, C_WHITE);
  fb->fillCircle(72, 74, 1, C_WHITE);
  fb->fillCircle(96, 86, 2, C_WHITE);
  fb->fillCircle(120, 70, 1, C_WHITE);

  // 发光弯月
  int mx = 186 + (int)(g_tiltX * 14.0f);
  int my = 54 + (int)(g_tiltY * 11.0f);
  fb->fillCircle(mx, my, 17, rgb(254, 246, 198));
  fb->fillCircle(mx + 8, my - 5, 15, C_BLACK);

  // 流星
  if (millis() > g_nextMeteorMs) {
    g_nextMeteorMs = millis() + random(2600, 5200);
    for (int i = 0; i < 2; i++) if (!g_meteor[i].active) {
      g_meteor[i] = { true, (float)random(130, 236), (float)random(8, 65), -5.8f, 3.3f, 22, 22 };
      break;
    }
  }
  for (int i = 0; i < 2; i++) {
    Meteor& m = g_meteor[i];
    if (!m.active) continue;
    m.x += m.vx + g_tiltX * 1.1f;
    m.y += m.vy + g_tiltY * 0.8f;
    if (--m.life <= 0) { m.active = false; continue; }
    int tx = (int)(m.x - m.vx * 5.5f);
    int ty = (int)(m.y - m.vy * 5.5f);
    fb->drawLine((int)m.x, (int)m.y, tx, ty, rgb(148, 210, 255));
    fb->fillCircle((int)m.x, (int)m.y, 2, C_WHITE);
  }

  // 远山荧光轮廓线（底部保持纯黑透明）
  int prevM = 200;
  for (int x = 0; x < SCREEN_W; x += 6) {
    int h = 198 + (int)(sinf(x * 0.032f) * 14.0f + cosf(x * 0.08f) * 6.0f);
    if (x > 0) fb->drawLine(x - 6, prevM, x, h, rgb(44, 82, 148));
    prevM = h;
  }
}

// ===== 模式 4：太空模式 =====
void renderSpace() {
  fb->fillScreen(C_BLACK);

  // 背景星海
  for (int i = 0; i < NUM_STARS; i++) {
    Star& s = g_stars[i];
    int sx = (int)(s.x - g_t * s.depth * 2.5f) % SCREEN_W;
    if (sx < 0) sx += SCREEN_W;
    int sy = (int)s.y;
    float tw = sinf(g_t * s.speed + s.phase) * 0.5f + 0.5f;
    fb->drawPixel(sx, sy, blend565(rgb(14, 16, 40), s.col, (uint8_t)(70 + tw * 185)));
  }

  // 发光土星（带后环、星球、前环层次）
  int px = 178 + (int)(g_tiltX * 10.0f);
  int py = 66 + (int)(g_tiltY * 8.0f);
  int ringH = 8 + (int)(sinf(g_t * 0.8f) * 2.0f);
  fb->drawEllipse(px, py, 44, ringH, rgb(120, 102, 210));
  fb->drawEllipse(px, py, 38, ringH - 2, C_CYAN);
  fb->fillCircle(px, py, 24, rgb(44, 30, 88));
  fb->fillCircle(px - 6, py - 6, 16, rgb(86, 56, 148));
  fb->fillCircle(px - 9, py - 9, 8, rgb(146, 118, 216));
  fb->drawCircle(px, py, 24, C_PURPLE);
  // 重绘前半圈星环
  for (int a = 0; a <= 180; a += 4) {
    float rad = a * PI / 180.0f;
    int rx = px + (int)(cosf(rad) * 44.0f);
    int ry = py + (int)(sinf(rad) * ringH);
    fb->fillCircle(rx, ry, 1, C_CYAN);
  }

  // 小卫星沿轨道公转
  int mx = 52 + (int)(cosf(g_t * 0.9f) * 28.0f);
  int my = 56 + (int)(sinf(g_t * 0.9f) * 14.0f);
  fb->fillCircle(mx, my, 9, rgb(70, 82, 108));
  fb->drawCircle(mx, my, 9, rgb(180, 198, 224));
  fb->fillCircle(mx - 3, my - 2, 2, rgb(118, 132, 162));

  // 飘过的小飞碟 UFO
  g_ufoX += 0.9f;
  if (g_ufoX > 280) g_ufoX = -40;
  int ux = (int)g_ufoX;
  int uy = constrain(196 + (int)(sinf(g_t * 3.0f) * 5.0f + g_tiltY * 18.0f), 150, 224);
  fb->fillEllipse(ux, uy - 4, 8, 6, rgb(20, 74, 88));
  fb->drawEllipse(ux, uy - 4, 8, 6, C_CYAN);
  fb->fillEllipse(ux, uy, 18, 5, rgb(44, 58, 86));
  fb->drawEllipse(ux, uy, 18, 5, C_SLATE);
  uint16_t lightCol = ((int)(g_t * 8.0f) % 2 == 0) ? C_GOLD : C_PINK;
  fb->fillCircle(ux - 9, uy + 1, 1, lightCol);
  fb->fillCircle(ux, uy + 2, 1, C_CYAN);
  fb->fillCircle(ux + 9, uy + 1, 1, lightCol);

  // 可爱漂浮宇航员（跟随倾斜轻微漂移 + 摆手蹬腿）
  g_astroX = constrain(g_astroX + g_tiltX * 2.8f, 44.0f, 196.0f);
  g_astroY = constrain(g_astroY + g_tiltY * 2.4f, 68.0f, 184.0f);
  int ax = (int)g_astroX;
  int ay = (int)g_astroY + (int)(sinf(g_t * 2.2f) * 8.0f);
  int aArm = (int)(sinf(g_t * 3.1f) * 5.0f);
  int aLeg = (int)(sinf(g_t * 2.8f) * 4.0f);

  // 飘荡的氧气软管
  fb->drawLine(ax - 12, ay + 6, ax - 30, ay + 18 + aArm, C_CYAN);
  fb->drawLine(ax - 30, ay + 18 + aArm, ax - 42, ay + 8, C_BLUE);

  // 背包
  fb->fillRoundRect(ax - 15, ay - 6, 8, 22, 3, rgb(92, 108, 134));
  fb->drawRoundRect(ax - 15, ay - 6, 8, 22, 3, C_WHITE);
  // 腿
  fb->fillRoundRect(ax - 7, ay + 15, 7, 15 + aLeg / 2, 3, C_WHITE);
  fb->fillRoundRect(ax + 2, ay + 15, 7, 15 - aLeg / 2, 3, C_WHITE);
  fb->fillRoundRect(ax - 8, ay + 27 + aLeg / 2, 9, 4, 2, C_CYAN);
  fb->fillRoundRect(ax + 1, ay + 27 - aLeg / 2, 9, 4, 2, C_CYAN);
  // 身体
  fb->fillRoundRect(ax - 10, ay - 5, 21, 22, 5, rgb(226, 232, 240));
  fb->drawRoundRect(ax - 10, ay - 5, 21, 22, 5, C_WHITE);
  // 胸前彩色仪表盘
  fb->fillRect(ax - 5, ay + 1, 11, 7, rgb(24, 34, 52));
  fb->drawPixel(ax - 3, ay + 4, C_CORAL);
  fb->drawPixel(ax, ay + 4, C_GREEN);
  fb->drawPixel(ax + 3, ay + 4, C_CYAN);
  // 手臂
  fb->drawLine(ax - 10, ay, ax - 19, ay - 5 + aArm, C_WHITE);
  fb->fillCircle(ax - 19, ay - 5 + aArm, 3, C_CYAN);
  fb->drawLine(ax + 11, ay, ax + 20, ay - 4 - aArm, C_WHITE);
  fb->fillCircle(ax + 20, ay - 4 - aArm, 3, C_CYAN);
  // 头盔 + 金色反光面罩
  fb->fillCircle(ax, ay - 15, 13, rgb(226, 232, 240));
  fb->drawCircle(ax, ay - 15, 13, C_WHITE);
  fb->fillRoundRect(ax - 8, ay - 22, 16, 12, 5, rgb(20, 28, 48));
  fb->drawRoundRect(ax - 8, ay - 22, 16, 12, 5, C_GOLD);
  fb->drawLine(ax - 5, ay - 19, ax - 2, ay - 15, C_CYAN);
  fb->drawPixel(ax + 4, ay - 19, C_WHITE);
}

// ===== 模式 5：翻页时钟 =====
void drawFlipCard(int cx, int cy, int w, int h, int val, int oldVal, float prog, uint16_t cardBg, uint16_t border, uint16_t fg) {
  int x = cx - w / 2;
  int y = cy - h / 2;
  int mid = cy;
  char sNew[4], sOld[4];
  snprintf(sNew, sizeof(sNew), "%02d", val);
  snprintf(sOld, sizeof(sOld), "%02d", oldVal);

  // 卡片阴影与底座
  fb->fillRoundRect(x + 2, y + 4, w, h, 10, rgb(2, 4, 10));
  fb->fillRoundRect(x, y, w, h, 10, cardBg);
  fb->drawRoundRect(x, y, w, h, 10, border);

  // 翻页动画：上半页显示新数字，下半页随进度翻落
  fb->setTextSize(6);
  int tx = cx - 34;
  int ty = cy - 21;

  // 新数字底图
  fb->setTextColor(fg);
  fb->setCursor(tx, ty);
  fb->print(sNew);

  if (prog < 1.0f) {
    if (prog < 0.5f) {
      // 上半部分旧数字折叠下来
      float f = 1.0f - prog * 2.0f;
      int fh = (int)((h / 2) * f);
      fb->fillRect(x + 2, mid - fh, w - 4, fh, blend565(cardBg, rgb(6, 8, 16), (uint8_t)(prog * 180)));
      fb->drawFastHLine(x + 2, mid - fh, w - 4, border);
      fb->setTextColor(fg);
      if (fh > 16) {
        fb->setCursor(tx, ty);
        fb->print(sOld);
      }
    } else {
      // 下半部分新数字展开
      float f = (prog - 0.5f) * 2.0f;
      int fh = (int)((h / 2) * f);
      fb->fillRect(x + 2, mid, w - 4, (h / 2) - 2, cardBg);
      fb->fillRect(x + 2, mid, w - 4, fh, blend565(rgb(6, 8, 16), cardBg, (uint8_t)(f * 255)));
      fb->setTextColor(fg);
      if (fh > 16) {
        fb->setCursor(tx, ty);
        fb->print(sNew);
      }
    }
  }

  // 标志性翻页时钟中间折缝 + 两侧铰链卡扣
  fb->fillRect(x + 1, mid - 2, w - 2, 4, rgb(4, 6, 12));
  fb->fillRect(x, mid - 5, 4, 10, border);
  fb->fillRect(x + w - 4, mid - 5, 4, 10, border);
}

void renderFlipClock() {
  time_t tn = time(nullptr);
  struct tm* ti = localtime(&tn);

  if (ti->tm_min != g_prevMin) {
    g_fromMin = (g_prevMin < 0) ? ti->tm_min : g_prevMin;
    g_dispMin = ti->tm_min;
    g_prevMin = ti->tm_min;
    g_flipM = 0.0f;
  }
  if (ti->tm_hour != g_prevHour) {
    g_fromHour = (g_prevHour < 0) ? ti->tm_hour : g_prevHour;
    g_dispHour = ti->tm_hour;
    g_prevHour = ti->tm_hour;
    g_flipH = 0.0f;
  }

  if (g_flipM < 1.0f) g_flipM = min(1.0f, g_flipM + 0.14f);
  if (g_flipH < 1.0f) g_flipH = min(1.0f, g_flipH + 0.14f);

  uint16_t bgTop  = C_BLACK;
  uint16_t bgBot  = C_BLACK;
  uint16_t cardBg = g_clkTheme ? C_CARD_AMB : C_CARD;
  uint16_t border = g_clkTheme ? C_CARD_AB : C_CARD_HI;
  uint16_t fg     = g_clkTheme ? C_ORANGE : C_CYAN;
  uint16_t accent = g_clkTheme ? C_GOLD : C_PURPLE;

  fb->fillScreen(C_BLACK);

  // 顶部日期栏
  fb->setTextSize(2);
  fb->setTextColor(C_SLATE);
  fb->setCursor(58, 22);
  fb->printf("%04d-%02d-%02d", ti->tm_year + 1900, ti->tm_mon + 1, ti->tm_mday);

  // 左右两个大号翻页卡片（HH : MM）
  drawFlipCard(62, 112, 98, 96, g_dispHour, g_fromHour, g_flipH, cardBg, border, fg);
  drawFlipCard(178, 112, 98, 96, g_dispMin, g_fromMin, g_flipM, cardBg, border, fg);

  // 中间冒号呼吸闪烁
  bool colonOn = (ti->tm_sec % 2 == 0);
  uint16_t cCol = colonOn ? fg : blend565(bgBot, fg, 60);
  fb->fillCircle(120, 98, 3, cCol);
  fb->fillCircle(120, 126, 3, cCol);

  // 底部秒进度条 + 温度胶囊
  int barW = 196;
  int barX = 22;
  int filled = (ti->tm_sec * barW) / 59;
  fb->fillRoundRect(barX, 178, barW, 6, 3, border);
  if (filled > 0) fb->fillRoundRect(barX, 178, filled, 6, 3, accent);

  fb->fillRoundRect(74, 196, 92, 24, 10, cardBg);
  fb->drawRoundRect(74, 196, 92, 24, 10, border);
  fb->setTextSize(2);
  fb->setTextColor(fg);
  fb->setCursor(86, 201);
  fb->printf("%.1fC", g_tempC);
}


// ===== 模式 6：相册 / 动图（LittleFS 流式读取，支持断电记忆）=====
#define MEDIA_PATH "/media.bin"
struct __attribute__((packed)) MediaHeader {
  char magic[4];      // "BGM1"
  uint16_t width;     // 240 (静图) 或 120 (动图，屏幕 2x 放大)
  uint16_t height;
  uint16_t frames;    // 帧数 (1=静图, >1=动图)
  uint16_t delayMs;   // 帧间隔 ms
  uint32_t reserved;
};

bool g_hasMedia = false;
MediaHeader g_mHdr;
uint16_t g_curFrame = 0;
unsigned long g_lastMediaTick = 0;
File g_mediaFile;
File g_uploadFile;
bool g_uploadOk = false;

void closeMedia() {
  if (g_mediaFile) g_mediaFile.close();
  g_hasMedia = false;
  g_curFrame = 0;
}

void openMedia() {
  closeMedia();
  if (!LittleFS.exists(MEDIA_PATH)) return;
  File f = LittleFS.open(MEDIA_PATH, "r");
  if (!f || f.size() < sizeof(MediaHeader)) { if (f) f.close(); return; }
  MediaHeader h;
  if (f.read((uint8_t*)&h, sizeof(h)) != sizeof(h)) { f.close(); return; }
  if (memcmp(h.magic, "BGM1", 4) != 0 || h.frames == 0 ||
      (h.width != 240 && h.width != 120) || (h.height != 240 && h.height != 120)) {
    f.close();
    return;
  }
  size_t expected = sizeof(MediaHeader) + (size_t)h.width * h.height * 2 * h.frames;
  if (f.size() < expected) { f.close(); return; }
  g_mHdr = h;
  g_mediaFile = f;
  g_hasMedia = true;
  g_curFrame = 0;
  g_lastMediaTick = 0;
}

void drawMediaFrame(uint16_t idx) {
  if (!g_hasMedia || !g_mediaFile || !fb) return;
  uint32_t frameBytes = (uint32_t)g_mHdr.width * g_mHdr.height * 2;
  uint32_t offset = sizeof(MediaHeader) + (uint32_t)idx * frameBytes;
  if (!g_mediaFile.seek(offset)) return;
  uint16_t* dst = fb->getBuffer();
  if (g_mHdr.width == SCREEN_W && g_mHdr.height == SCREEN_H) {
    // 240x240 静图直接读入帧缓存
    g_mediaFile.read((uint8_t*)dst, frameBytes);
  } else if (g_mHdr.width == 120 && g_mHdr.height == 120) {
    // 120x120 动图逐行读入并 2x 放大至 240x240
    uint16_t rowBuf[120];
    for (int y = 0; y < 120; y++) {
      g_mediaFile.read((uint8_t*)rowBuf, 120 * 2);
      uint16_t* d0 = dst + (y * 2) * SCREEN_W;
      uint16_t* d1 = d0 + SCREEN_W;
      for (int x = 0; x < 120; x++) {
        uint16_t p = rowBuf[x];
        d0[x * 2] = p;
        d0[x * 2 + 1] = p;
        d1[x * 2] = p;
        d1[x * 2 + 1] = p;
      }
    }
  }
}

void renderMedia() {
  if (!g_hasMedia) {
    fb->fillScreen(C_BLACK);
    fb->drawRoundRect(26, 68, 188, 104, 14, C_CARD_HI);
    fb->setTextSize(2);
    fb->setTextColor(C_CYAN);
    fb->setCursor(72, 96);
    fb->print("NO MEDIA");
    fb->setTextSize(1);
    fb->setTextColor(C_SLATE);
    fb->setCursor(54, 130);
    fb->print("Upload JPG / PNG / GIF");
    fb->setCursor(66, 146);
    fb->print("at 192.168.4.1");
    return;
  }
  unsigned long now = millis();
  if (g_lastMediaTick == 0) {
    g_lastMediaTick = now;
    drawMediaFrame(g_curFrame);
  } else if (g_mHdr.frames > 1 && now - g_lastMediaTick >= max((uint16_t)45, g_mHdr.delayMs)) {
    g_lastMediaTick = now;
    g_curFrame = (g_curFrame + 1) % g_mHdr.frames;
    drawMediaFrame(g_curFrame);
  }
}

// ===== 手机 WebUI（已移除番茄钟，新增星空/太空/翻页时钟）=====
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="zh-CN"><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>BikiniGlow 控制台</title>
<style>
:root{--bg:#030712;--c:#0b1220;--l:#1e3252;--cy:#22d3ee;--pk:#ff7eb6;--pu:#818cf8;--t:#e2e8f0}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;padding:14px;font-family:-apple-system,sans-serif;background:var(--bg);color:var(--t)}
.w{max-width:420px;margin:0 auto;display:flex;flex-direction:column;gap:12px}
h1{margin:0;font-size:18px;display:flex;justify-content:space-between;align-items:center}
.card{background:var(--c);border:1px solid var(--l);border-radius:14px;padding:12px}
.g3{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}
.g2{display:grid;grid-template-columns:repeat(2,1fr);gap:8px}
button{border:1px solid var(--l);background:#14223a;color:#fff;padding:9px 4px;border-radius:9px;font-size:12px}
button.a{background:rgba(34,211,238,.22);border-color:var(--cy);font-weight:600}
button.pk{background:rgba(255,126,182,.2);border-color:var(--pk)}
button.p{background:rgba(129,140,248,.22);border-color:var(--pu);font-weight:600}
.pad{width:100%;aspect-ratio:1/1;border:1px dashed var(--cy);border-radius:12px;background:#02060e;display:flex;align-items:center;justify-content:center;color:var(--cy);font-size:13px;margin-top:8px}
input[type=range]{width:100%;accent-color:var(--cy)}
.lb{font-size:12px;color:#7e93b3;margin-bottom:7px;display:flex;justify-content:space-between}
</style></head><body><div class="w">
<h1>BikiniGlow V2 <span style="font-size:11px;color:var(--cy)" id="inf">ST7789</span></h1>
<div class="card"><div class="lb"><span>切换模式（实体按键亦可切换）</span><span>6 个纯净模式</span></div>
<div class="g3" id="mb">
<button data-m="0" class="a">比奇堡</button><button data-m="1">抓水母</button><button data-m="2">烟花</button>
<button data-m="3">星空</button><button data-m="4">太空</button><button data-m="5">翻页时钟</button>
<button data-m="6" style="grid-column:span 3">相册 / 动图</button>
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
<div class="card"><div class="lb"><span>上传图片 / 动图（自动适配棱镜 · 断电记忆）</span><span id="upst">支持 JPG/PNG/GIF</span></div>
<div style="display:flex;gap:8px;align-items:center">
<canvas id="pv" width="120" height="120" style="width:72px;height:72px;border-radius:10px;border:1px solid var(--l);background:#02060e;flex-shrink:0"></canvas>
<div style="flex:1;display:flex;flex-direction:column;gap:6px">
<input type="file" id="mf" accept="image/*,.gif" style="font-size:11px;color:var(--t);width:100%">
<div class="g2">
<button class="a" onclick="upMedia()">上传并显示</button>
<button onclick="api('/delmedia');document.getElementById('upst').textContent='已清除'">清除</button>
</div></div></div></div>
<div class="card"><div class="lb"><span>棱镜方向（实时调节 · 断电记忆）</span><span id="dinf">0° · 垂直镜像</span></div>
<div style="display:grid;grid-template-columns:repeat(4,1fr);gap:6px;margin-bottom:8px" id="rb">
<button data-r="0" class="a">0°</button><button data-r="1">90°</button><button data-r="2">180°</button><button data-r="3">270°</button>
</div>
<div class="g2">
<button id="fxBtn" onclick="fx=1-fx;api('/set?fx='+fx);updDisp()">水平镜像：关</button>
<button id="fyBtn" class="a" onclick="fy=1-fy;api('/set?fy='+fy);updDisp()">垂直镜像：开</button>
</div></div>
<div class="card"><div class="lb"><span>时钟 / 游戏 / 亮度</span></div>
<div class="g2" style="margin-bottom:8px"><button onclick="clk=1-clk;api('/set?clk='+clk)">切换翻页时钟配色</button><button onclick="api('/resetscore')">重置抓水母分</button></div>
<div class="g2" style="margin-bottom:8px"><button id="flipBtn" onclick="fl=1-fl;this.classList.toggle('a',fl);this.textContent='扣放息屏：'+(fl?'开':'关');api('/set?flip='+fl)">扣放息屏：关</button><button onclick="api('/set?bri=255')">恢复最亮</button></div>
<input type="range" min="30" max="255" value="235" onchange="api('/set?bri='+this.value)"></div>
</div><script>
let clk=0,fl=0,rot=0,fx=0,fy=1;const api=u=>fetch(u).catch(()=>{});
const updDisp=()=>{document.getElementById('fxBtn').classList.toggle('a',fx==1);document.getElementById('fxBtn').textContent='水平镜像：'+(fx?'开':'关');document.getElementById('fyBtn').classList.toggle('a',fy==1);document.getElementById('fyBtn').textContent='垂直镜像：'+(fy?'开':'关');document.querySelectorAll('#rb button').forEach(b=>b.classList.toggle('a',b.getAttribute('data-r')==rot));document.getElementById('dinf').textContent=`${rot*90}° · ${fx?'水平':''}${fy?'垂直':''}${(!fx&&!fy)?'正常':'镜像'}`;};
api('/time?ts='+(Math.floor(Date.now()/1000)-(new Date().getTimezoneOffset()*60)));
setInterval(()=>fetch('/st').then(r=>r.json()).then(d=>{document.getElementById('inf').textContent=`${d.t.toFixed(1)}°C · 分${d.s}`;document.querySelectorAll('#mb button').forEach(b=>b.classList.toggle('a',b.getAttribute('data-m')==d.m));if(d.rot!==undefined){rot=d.rot;fx=d.fx;fy=d.fy;updDisp();}}).catch(()=>{}),2500);
const grp=(id,at,p)=>document.querySelectorAll(`#${id} button[${at}]`).forEach(b=>b.onclick=()=>{document.querySelectorAll(`#${id} button[${at}]`).forEach(x=>x.classList.remove('a'));b.classList.add('a');api(`/set?${p}=${b.getAttribute(at)}`);});
grp('mb','data-m','mode');grp('fb','data-f','fw');
document.querySelectorAll('#rb button').forEach(b=>b.onclick=()=>{rot=+b.getAttribute('data-r');api('/set?rot='+rot);updDisp();});
document.getElementById('pad').addEventListener('pointerdown',e=>{const r=e.currentTarget.getBoundingClientRect();api(`/fire?x=${Math.round((e.clientX-r.left)/r.width*240)}&y=${Math.round((e.clientY-r.top)/r.height*240)}`);});

const to565=(rgba,w,h)=>{const out=new Uint8Array(w*h*2);let j=0;for(let i=0;i<rgba.length;i+=4){const r=rgba[i],g=rgba[i+1],b=rgba[i+2];const c=((r&0xF8)<<8)|((g&0xFC)<<3)|(b>>3);out[j++]=c&0xFF;out[j++]=(c>>8)&0xFF;}return out;};
const drawCover=(ctx,src,sw,sh,dw,dh)=>{const sc=Math.max(dw/sw,dh/sh);const nw=sw*sc,nh=sh*sc;ctx.fillStyle='#000';ctx.fillRect(0,0,dw,dh);ctx.drawImage(src,(dw-nw)/2,(dh-nh)/2,nw,nh);};
function decodeGif(bytes,maxF){
  let p=0;const r16=()=>{const v=bytes[p]|(bytes[p+1]<<8);p+=2;return v;};
  if(String.fromCharCode(bytes[0],bytes[1],bytes[2])!=='GIF')throw new Error('not gif');
  p=6;const W=r16(),H=r16(),pf=bytes[p++],gf=pf&0x80,gs=gf?(1<<((pf&7)+1)):0;p+=2;
  const gct=gf?bytes.slice(p,p+gs*3):null;p+=gs*3;
  const lzw=(mc,d,len)=>{
    const cl=1<<mc,eoi=cl+1;let cs=mc+1,nc=eoi+1,mk=(1<<cs)-1,bb=0,bc=0,dp=0,op=0,oc=-1,fb=0;
    const pre=new Int32Array(4096),suf=new Uint8Array(4096),st=new Uint8Array(4096),out=new Uint8Array(len);
    for(let i=0;i<cl;i++)suf[i]=i;
    while(op<len){
      while(bc<cs){if(dp>=d.length)return out;bb|=d[dp++]<<bc;bc+=8;}
      let c=bb&mk;bb>>=cs;bc-=cs;
      if(c===cl){cs=mc+1;mk=(1<<cs)-1;nc=eoi+1;oc=-1;continue;}
      if(c===eoi)break;
      if(oc===-1){out[op++]=suf[c];oc=c;fb=suf[c];continue;}
      let ic=c,sp=0;if(c>=nc){st[sp++]=fb;c=oc;}
      while(c>=cl&&sp<4095){st[sp++]=suf[c];c=pre[c];}
      fb=suf[c];st[sp++]=fb;
      while(sp>0&&op<len)out[op++]=st[--sp];
      if(nc<4096){pre[nc]=oc;suf[nc]=fb;nc++;if(nc===(1<<cs)&&cs<12){cs++;mk=(1<<cs)-1;}}
      oc=ic;
    }
    return out;
  };
  const frames=[],comp=new Uint8ClampedArray(W*H*4);
  let delay=90,trans=-1,disp=0;
  while(p<bytes.length&&frames.length<maxF){
    const blk=bytes[p++];
    if(blk===0x3B)break;
    if(blk===0x21){
      const lbl=bytes[p++];
      if(lbl===0xF9){p++;const f=bytes[p++];disp=(f>>2)&7;const tf=f&1;delay=r16()*10;if(delay<50)delay=90;trans=tf?bytes[p++]:(p++,-1);p++;}
      else{let n;while((n=bytes[p++])>0)p+=n;}
    }else if(blk===0x2C){
      const ix=r16(),iy=r16(),iw=r16(),ih=r16(),lp=bytes[p++],lf=lp&0x80,il=lp&0x40,ls=lf?(1<<((lp&7)+1)):0;
      const ct=lf?bytes.slice(p,p+ls*3):gct;p+=ls*3;
      const mc=bytes[p++],ch=[];let tot=0,n;
      while((n=bytes[p++])>0){ch.push(bytes.subarray(p,p+n));tot+=n;p+=n;}
      const raw=new Uint8Array(tot);let off=0;for(const c of ch){raw.set(c,off);off+=c.length;}
      const idx=lzw(mc,raw,iw*ih),prev=disp===3?comp.slice():null;
      let row=0,pa=0;const sa=[0,4,2,1],st=[8,8,4,2];
      for(let sy=0;sy<ih;sy++){
        let dy=il?(iy+row):(iy+sy);
        if(il){row+=st[pa];while(row>=ih&&pa<3){pa++;row=sa[pa];}}
        if(dy<0||dy>=H)continue;
        for(let sx=0;sx<iw;sx++){
          const dx=ix+sx;if(dx<0||dx>=W)continue;
          const ci=idx[sy*iw+sx];if(ci===trans)continue;
          const o=(dy*W+dx)*4;comp[o]=ct[ci*3];comp[o+1]=ct[ci*3+1];comp[o+2]=ct[ci*3+2];comp[o+3]=255;
        }
      }
      frames.push({rgba:comp.slice(),delay});
      if(disp===2){for(let sy=0;sy<ih;sy++){const dy=iy+sy;if(dy<0||dy>=H)continue;for(let sx=0;sx<iw;sx++){const dx=ix+sx;if(dx<0||dx>=W)continue;const o=(dy*W+dx)*4;comp[o]=comp[o+1]=comp[o+2]=comp[o+3]=0;}}}
      else if(disp===3&&prev)comp.set(prev);
      trans=-1;disp=0;
    }else break;
  }
  return{W,H,frames};
}
async function upMedia(){
  const inp=document.getElementById('mf'),st=document.getElementById('upst');
  if(!inp.files.length){st.textContent='请先选择图片或动图';return;}
  const file=inp.files[0];st.textContent='解析中...';
  try{
    let w=240,h=240,frames=[],delayMs=90;
    const pv=document.getElementById('pv').getContext('2d');
    const isGif=(file.type==='image/gif'||file.name.toLowerCase().endsWith('.gif'));
    if(isGif){
      // 纯 JS 离线 GIF 解码：兼容 vivo/OPPO/小米/Safari/Chrome 及 HTTP 局域网！
      const buf=new Uint8Array(await file.arrayBuffer());
      const gif=decodeGif(buf,48);
      if(!gif.frames.length)throw new Error('empty gif');
      let picked=gif.frames;
      if(picked.length>28){const s=[];for(let i=0;i<28;i++)s.push(picked[Math.floor(i*picked.length/28)]);picked=s;}
      if(picked.length>1){w=120;h=120;}
      delayMs=Math.min(400,Math.max(60,picked[0].delay||90));
      const tmp=document.createElement('canvas');tmp.width=gif.W;tmp.height=gif.H;const tx=tmp.getContext('2d');
      const cv=document.createElement('canvas');cv.width=w;cv.height=h;const cx=cv.getContext('2d');
      for(let i=0;i<picked.length;i++){
        tx.putImageData(new ImageData(picked[i].rgba,gif.W,gif.H),0,0);
        drawCover(cx,tmp,gif.W,gif.H,w,h);
        if(i===0)drawCover(pv,cv,w,h,120,120);
        frames.push(to565(cx.getImageData(0,0,w,h).data,w,h));
      }
    }else{
      const bmp=await createImageBitmap(file);
      const cv=document.createElement('canvas');cv.width=w;cv.height=h;const cx=cv.getContext('2d');
      drawCover(cx,bmp,bmp.width,bmp.height,w,h);
      drawCover(pv,cv,w,h,120,120);
      frames.push(to565(cx.getImageData(0,0,w,h).data,w,h));
      bmp.close();
    }
    const hdr=new Uint8Array(16),dv=new DataView(hdr.buffer);
    hdr[0]=66;hdr[1]=71;hdr[2]=77;hdr[3]=49;
    dv.setUint16(4,w,true);dv.setUint16(6,h,true);dv.setUint16(8,frames.length,true);dv.setUint16(10,delayMs,true);
    const total=16+frames.reduce((a,b)=>a+b.length,0);
    st.textContent=`上传中 ${(total/1024).toFixed(0)}KB (${frames.length}帧)...`;
    const fd=new FormData();
    fd.append('f',new Blob([hdr,...frames],{type:'application/octet-stream'}),'media.bin');
    const r=await fetch('/upload',{method:'POST',body:fd});
    st.textContent=r.ok?`已显示！${frames.length}帧 · ${(total/1024).toFixed(0)}KB`:'上传失败';
  }catch(e){st.textContent='解析失败，换个GIF/图试试';}
}
</script></body></html>
)rawliteral";

void setupRoutes() {
  server.on("/", []() { server.send_P(200, "text/html; charset=utf-8", INDEX_HTML); });
  server.on("/st", []() {
    char b[96];
    snprintf(b, sizeof(b), "{\"t\":%.1f,\"s\":%d,\"m\":%d,\"rot\":%d,\"fx\":%d,\"fy\":%d}", g_tempC, g_score, g_mode, g_rot, g_flipX ? 1 : 0, g_flipY ? 1 : 0);
    server.send(200, "application/json", b);
  });
  server.on("/time", []() {
    if (server.hasArg("ts")) {
      struct timeval tv = { .tv_sec = (time_t)server.arg("ts").toInt(), .tv_usec = 0 };
      settimeofday(&tv, nullptr);
      g_prevHour = -1;
      g_prevMin = -1;
    }
    server.send(200, "text/plain", "OK");
  });
  server.on("/set", []() {
    if (server.hasArg("mode")) switchMode(server.arg("mode").toInt());
    if (server.hasArg("fw")) g_fwType = constrain(server.arg("fw").toInt(), 0, 6);
    if (server.hasArg("clk")) g_clkTheme = server.arg("clk").toInt() ? 1 : 0;
    if (server.hasArg("rot")) { g_rot = constrain(server.arg("rot").toInt(), 0, 3); tft.setRotation(g_rot); saveDispPrefs(); }
    if (server.hasArg("fx"))  { g_flipX = (server.arg("fx").toInt() == 1); saveDispPrefs(); }
    if (server.hasArg("fy"))  { g_flipY = (server.arg("fy").toInt() == 1); saveDispPrefs(); }
    if (server.hasArg("flip")) {
      g_autoFlipSleep = (server.arg("flip").toInt() == 1);
      if (!g_autoFlipSleep) { g_sleep = false; analogWrite(TFT_BLK, g_bri); }
    }
    if (server.hasArg("bri")) {
      g_bri = constrain(server.arg("bri").toInt(), 30, 255);
      if (!g_sleep) analogWrite(TFT_BLK, g_bri);
    }
    server.send(200, "text/plain", "OK");
  });
  server.on("/sp", []() { spawnActor(constrain(server.arg("t").toInt(), 0, 11)); server.send(200, "text/plain", "OK"); });
  server.on("/resetscore", []() { g_score = 0; server.send(200, "text/plain", "OK"); });
  server.on("/fire", []() { launchFw(server.arg("x").toInt(), server.arg("y").toInt(), g_fwType); server.send(200, "text/plain", "OK"); });
  server.on("/salvo", []() {
    launchFw(56, 70, g_fwType);
    launchFw(120, 56, g_fwType);
    launchFw(184, 74, g_fwType);
    server.send(200, "text/plain", "OK");
  });
  server.on("/upload", HTTP_POST,
    []() {
      openMedia();
      if (g_uploadOk && g_hasMedia) {
        switchMode(6);
        server.send(200, "text/plain", "OK");
      } else {
        server.send(500, "text/plain", "FAIL");
      }
    },
    []() {
      HTTPUpload& up = server.upload();
      if (up.status == UPLOAD_FILE_START) {
        closeMedia();
        g_uploadOk = false;
        g_uploadFile = LittleFS.open(MEDIA_PATH, "w");
      } else if (up.status == UPLOAD_FILE_WRITE) {
        if (g_uploadFile) g_uploadFile.write(up.buf, up.currentSize);
      } else if (up.status == UPLOAD_FILE_END) {
        if (g_uploadFile) { g_uploadFile.close(); g_uploadOk = true; }
      } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (g_uploadFile) g_uploadFile.close();
        LittleFS.remove(MEDIA_PATH);
        g_uploadOk = false;
      }
    }
  );
  server.on("/delmedia", []() {
    closeMedia();
    LittleFS.remove(MEDIA_PATH);
    server.send(200, "text/plain", "OK");
  });
  server.begin();
}

void setup() {
  Serial.begin(115200);
  // 关键：在启动 Wi-Fi 之前先分配全屏帧缓存，避免堆内存碎片
  fb = new GFXcanvas16(SCREEN_W, SCREEN_H);

  pinMode(TFT_BLK, OUTPUT);
  digitalWrite(TFT_BLK, HIGH);
  pinMode(BTN_PIN, INPUT_PULLUP);
  initMPU();

  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(SCREEN_W, SCREEN_H, SPI_MODE3);
  tft.setSPISpeed(16000000);
  prefs.begin("bglow", true);
  g_rot   = prefs.getInt("rot", 0);
  g_flipX = prefs.getBool("fx", false);
  g_flipY = prefs.getBool("fy", true);
  prefs.end();
  tft.setRotation(g_rot);

  if (fb) {
    fb->fillScreen(C_BG);
    fb->setTextColor(C_CYAN);
    fb->setTextSize(3);
    fb->setCursor(32, 108);
    fb->print("BikiniGlow");
    pushFrame();
    delay(550);
  }
  analogWrite(TFT_BLK, g_bri);

  randomSeed(esp_random());
  initStars();
  for (int i = 0; i < 14; i++) {
    g_orbs[i] = { (float)random(12, 228), (float)random(12, 210), 0.30f + random(0, 6) / 10.0f, (uint8_t)random(1, 3) };
  }
  for (int i = 0; i < MAX_ACTORS; i++) g_actors[i].active = false;
  spawnActor(1);  // 粉色派大星
  spawnActor(0);  // 海绵宝宝（无渔网）
  spawnActor(5);  // 魔鬼鱼
  spawnActor(6);  // 热带鱼

  if (LittleFS.begin(true)) openMedia();
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  delay(100);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  setupRoutes();

  g_toastUntil = millis() + 1200;
}

void loop() {
  server.handleClient();
  unsigned long now = millis();

  // 可靠实体按键消抖（下降沿单次触发：短按一次切一个模式）
  int reading = digitalRead(BTN_PIN);
  if (reading != g_btnLastReading) {
    g_btnLastChange = now;
    g_btnLastReading = reading;
  }
  if ((now - g_btnLastChange) > 45 && reading != g_btnStableState) {
    g_btnStableState = reading;
    if (g_btnStableState == LOW) {
      if (g_sleep) {
        g_sleep = false;
        analogWrite(TFT_BLK, g_bri);
      } else {
        switchMode(g_mode + 1);
      }
    }
  }

  if (now - g_lastMpu >= 60) {
    g_lastMpu = now;
    readMPU();
  }
  if (g_sleep || !fb) return;

  // 约 18~20 FPS 全帧双缓冲推送，杜绝频闪！
  if (now - g_lastFrame >= 45) {
    g_lastFrame = now;
    g_t += 0.05f;

    switch (g_mode) {
      case 0: renderBikini(); break;
      case 1: renderCatchGame(); break;
      case 2: renderFireworks(); break;
      case 3: renderStarrySky(); break;
      case 4: renderSpace(); break;
      case 5: renderFlipClock(); break;
      case 6: renderMedia(); break;
    }

    drawToast();
    pushFrame();
  }
}
