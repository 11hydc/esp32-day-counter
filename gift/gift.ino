#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDR 0x3C
#define TOUCH_PIN 4

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
Preferences prefs;

// ===== 只改这三行：在一起的第一个日期 =====
// 写成 年 / 月 / 日，不用再换算成秒。
// 这一天在屏上显示为 0，第二天显示 1，以此类推。
const int START_Y = 2026;
const int START_M = 10;
const int START_D = 7;
// =========================================

// 想强制把天数清零重算，改成 true 烧一次，再改回 false 烧一次。
const bool RESET_NVS = false;

// 字号 2 时每个字符占 12px，屏宽 128，留 8px 边距后最多放 10 个字符。
// 这里的句子都在 10 个字符以内，整句居中显示，不滚动。
const char* const MESSAGES[] = {
  "I LOVE YOU",
  "MISS YOU",
  "ALL YOURS",
  "GOOD NIGHT",
  "BE MINE",
  "STAY CLOSE"
};
const int MSG_COUNT = sizeof(MESSAGES) / sizeof(MESSAGES[0]);

// 摸一下跳出来的那句，同样要 10 个字符以内
#define SPECIAL_MSG "FOR YOU"

uint32_t nvsDays = 0;
uint32_t gFlashDays = 0;   // 按编译日期算出的天数，reset 命令的兜底值
uint32_t dayAnchorMillis = 0;
uint32_t specialUntil = 0;
uint32_t lastTouch = 0;
uint32_t lastMsgSwitch = 0;
uint32_t wakeUntil = 0;
int msgIndex = 0;
bool awake = false;

// 触摸后亮屏时长。首次上电亮久一点，方便确认程序跑起来了。
#define LIGHT_MS 15000
#define FIRST_MS 20000

volatile bool touchFired = false;
void IRAM_ATTR onTouch() {
  touchFired = true;
}

const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

// 前置声明：Arduino 自动生成函数原型时对引用参数不稳，这里写死一份
bool parseDate(const char* s, int& y, int& m, int& d);

// 年月日 → UTC 秒。天数为 0 表示 1970-01-01。
// 这里的秒只用来做「差几天」，不做时钟显示，所以不用管时区。
uint32_t ymdEpoch(int y, int m, int d) {
  int yy = y - (m <= 2 ? 1 : 0);
  int era = (yy >= 0 ? yy : yy - 399) / 400;
  unsigned yoe = (unsigned)(yy - era * 400);
  unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long long days = (long long)era * 146097 + (long long)doe - 719468LL;
  if (days <= 0) return 0;
  return (uint32_t)(days * 86400LL);
}

// 用编译时间当基准。烧录那天电脑时间是准的就行，
// 之后哪怕拔电，天数也会存进 ESP32 的 NVS 里接着走。
uint32_t compileEpoch() {
  char buf[16];
  strncpy(buf, __DATE__, 15);
  buf[15] = '\0';
  char mon[4] = {0};
  int day = 1;
  int year = 1970;
  sscanf(buf, "%3s %d %d", mon, &day, &year);

  int month = 1;
  for (int i = 0; i < 12; i++) {
    if (strncmp(mon, MONTHS[i], 3) == 0) {
      month = i + 1;
      break;
    }
  }
  return ymdEpoch(year, month, day);
}

void drawHeart(int cx, int cy, int r) {
  display.fillCircle(cx - r / 2, cy - r / 3, r / 2, SSD1306_WHITE);
  display.fillCircle(cx + r / 2, cy - r / 3, r / 2, SSD1306_WHITE);
  display.fillTriangle(cx - r, cy - r / 3, cx + r, cy - r / 3, cx, cy + r, SSD1306_WHITE);
}

uint32_t daysNow() {
  return nvsDays + (millis() - dayAnchorMillis) / 86400000UL;
}

bool drawFrame(bool special) {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  display.setTextSize(1);
  display.setCursor(4, 1);
  display.print("DAY");

  unsigned long t = millis() % 1000;
  int r = 4;
  if (t < 130 || (t > 230 && t < 360)) r = 6;
  drawHeart(113, 7, r);

  char num[16];
  snprintf(num, sizeof(num), "%lu", (unsigned long)daysNow());

  int16_t x1, y1;
  uint16_t w, h;
  display.setTextSize(3);
  display.getTextBounds(num, 0, 0, &x1, &y1, &w, &h);
  display.setCursor((SCREEN_WIDTH - (int)w) / 2, 9);
  display.print(num);

  display.setTextSize(1);
  display.getTextBounds("TOGETHER", 0, 0, &x1, &y1, &w, &h);
  display.setCursor((SCREEN_WIDTH - (int)w) / 2, 35);
  display.print("TOGETHER");

  // 情话：句子都比屏窄，直接居中，不滚
  const char* msg = special ? SPECIAL_MSG : MESSAGES[msgIndex];
  display.setTextSize(2);
  display.getTextBounds(msg, 0, 0, &x1, &y1, &w, &h);
  display.setCursor((SCREEN_WIDTH - (int)w) / 2, 46);
  display.print(msg);

  display.display();
  return true;
}

// ==================== 串口校时 ====================
// 断电期间 ESP32 不会自己走时（没有备用 RTC），重新上电只能靠
// 编译日期 __DATE__ 兜底，那是个固定值，断电多久都补不回来。
// 所以留一个手动校准口：插 USB，打开串口监视器（115200），
// 输入 2026-12-31 回车，屏上的天数立刻改成那一天对应的值，
// 并写进 NVS，之后断电再上电按这个基准继续走。

// 上电后多久之内保持醒着等串口输入（毫秒）。
// 打开串口监视器会让板子复位，所以每次打开都落在这个窗口里。
#define SERIAL_WINDOW_MS 90000UL

bool parseDate(const char* s, int& y, int& m, int& d) {
  int a = 0, b = 0, c = 0;
  bool ok = false;

  if (sscanf(s, "%d-%d-%d", &a, &b, &c) == 3) {
    ok = true;
  } else if (sscanf(s, "%d/%d/%d", &a, &b, &c) == 3) {
    ok = true;
  } else if (strlen(s) == 8 && sscanf(s, "%4d%2d%2d", &a, &b, &c) == 3) {
    ok = true;
  }
  if (!ok) return false;

  if (a < 1970 || a > 2100 || b < 1 || b > 12 || c < 1 || c > 31) return false;

  static const uint8_t mdays[12] = {31, 29, 31, 30, 31, 30,
                                    31, 31, 30, 31, 30, 31};
  bool leap = (a % 4 == 0 && a % 100 != 0) || (a % 400 == 0);
  int maxd = mdays[b - 1];
  if (b == 2 && !leap) maxd = 28;
  if (c > maxd) return false;

  y = a; m = b; d = c;
  return true;
}

void printSerialHelp() {
  Serial.println();
  Serial.println("---- 串口校时 ----");
  Serial.println("输入日期后回车，天数立刻校准：");
  Serial.println("  2026-12-31    也支持 2026/12/31 或 20261231");
  Serial.println("  reset         退回按编译日期算的值");
  Serial.printf("上电后 %lu 秒内有效（打开本窗口会自动复位板子）\n",
                (unsigned long)(SERIAL_WINDOW_MS / 1000UL));
  Serial.println("没反应就按一下板上的 EN 键重启");
  Serial.println("------------------");
}

// 只给 reset 用，避免把 strings.h 的 strcasecmp 拖进来
bool isReset(const char* s) {
  const char* k = "reset";
  int i = 0;
  for (; s[i] && k[i]; i++) {
    char c = s[i];
    if (c >= 'A' && c <= 'Z') c += 32;
    if (c != k[i]) return false;
  }
  return s[i] == '\0' && k[i] == '\0';
}

void applyDays(uint32_t days, const char* why) {
  nvsDays = days;
  dayAnchorMillis = millis();
  prefs.putUInt("days", nvsDays);
  Serial.printf("%s -> DAY %lu\n", why, (unsigned long)nvsDays);

  // 立刻刷新一下屏，不用等触摸
  wakeUntil = millis() + 8000;
  specialUntil = 0;
  if (!awake) {
    display.ssd1306_command(SSD1306_DISPLAYON);
    awake = true;
  }
  drawFrame(false);
}

void handleSerialCmd(char* cmd) {
  // 去掉首尾空白
  while (*cmd == ' ') cmd++;
  int n = strlen(cmd);
  while (n > 0 && (cmd[n - 1] == ' ' || cmd[n - 1] == '\t')) cmd[--n] = '\0';
  if (n == 0) return;

  int y = 0, m = 0, d = 0;
  if (parseDate(cmd, y, m, d)) {
    uint32_t startEpoch = ymdEpoch(START_Y, START_M, START_D);
    uint32_t target = ymdEpoch(y, m, d);
    if (startEpoch == 0) {
      Serial.println("开始日期无效，先检查顶部 START_Y/M/D");
      return;
    }
    if (target < startEpoch) {
      Serial.printf("%04d-%02d-%02d 早于开始日 %04d-%02d-%02d，不生效\n",
                    y, m, d, START_Y, START_M, START_D);
      return;
    }
    uint32_t days = (target - startEpoch) / 86400UL;
    char why[48];
    snprintf(why, sizeof(why), "校准 %04d-%02d-%02d", y, m, d);
    applyDays(days, why);
    return;
  }

  if (isReset(cmd)) {
    applyDays(gFlashDays, "重置为编译日期");
    return;
  }

  Serial.print("看不懂：");
  Serial.println(cmd);
  printSerialHelp();
}

// 在 loop 里反复调用，攒够一行就处理
void pollSerial() {
  static char buf[32];
  static uint8_t len = 0;

  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r' || c == '\n') {
      if (len > 0) {
        buf[len] = '\0';
        handleSerialCmd(buf);
        len = 0;
      }
    } else if (len < sizeof(buf) - 1) {
      buf[len++] = c;
    } else {
      len = 0;   // 太长，丢掉重来
    }
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  if (!display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    for (;;) delay(10);
  }
  display.ssd1306_command(SSD1306_SETCONTRAST);
  display.ssd1306_command(150);   // 默认 255 太刺眼，放床头不合适
  display.clearDisplay();
  display.display();

  // TTP223 触摸模块：VCC 接 3V3，GND 接 GND，SIG 接 GPIO4。
  // 模块默认是点动模式、高电平有效，A/B 焊盘都不要短接。
  // 上电后模块自己校准，头 0.1 秒别摸。
  pinMode(TOUCH_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(TOUCH_PIN), onTouch, RISING);

  // light sleep 的 GPIO 唤醒只认电平不认边沿，摸着时是高电平。
  // 熄屏前会确认手指松开，避免刚睡着就被自己叫醒。
  gpio_wakeup_enable((gpio_num_t)TOUCH_PIN, GPIO_INTR_HIGH_LEVEL);
  esp_sleep_enable_gpio_wakeup();

  prefs.begin("gift", false);
  uint32_t savedEpoch = prefs.getUInt("epoch", 0);
  nvsDays = prefs.getUInt("days", 0);

  uint32_t startEpoch = ymdEpoch(START_Y, START_M, START_D);
  uint32_t flashEpoch = compileEpoch();

  // 起始日当天算第 0 天，之后差多少天就显示多少。
  // 例：10-07 是 0，10-08 是 1，12-01 是 55。
  // 分母 86400 不能省，漏了会变成几百万。
  gFlashDays = 0;
  if (startEpoch > 0 && flashEpoch >= startEpoch) {
    gFlashDays = (flashEpoch - startEpoch) / 86400UL;
  }

  // NVS 里超过 100 天数的值当脏数据丢掉
  if (nvsDays > 36500UL) nvsDays = 0;

  // 只有两种情况要按编译日期重算：
  //   1 开始日期变了（NVS 里存的 epoch 对不上）
  //   2 显式要求清零
  // 其余一律「只增不减」：NVS 比编译算出来的大就信 NVS。
  // 旧版这里写的是 nvsDays > flashDays + 2 就重置，容差只有两天，
  // 通电跑一阵再重烧固件会把天数打回去，现在去掉这个判断。
  if (RESET_NVS || savedEpoch != startEpoch) {
    nvsDays = gFlashDays;
    prefs.putUInt("days", nvsDays);
    prefs.putUInt("epoch", startEpoch);
  } else if (gFlashDays > nvsDays) {
    nvsDays = gFlashDays;
    prefs.putUInt("days", nvsDays);
  }
  dayAnchorMillis = millis();

  Serial.printf("start=%04d-%02d-%02d  flashEpoch=%lu  flashDays=%lu  saved=%lu  ->  days=%lu\n",
                START_Y, START_M, START_D,
                (unsigned long)flashEpoch, (unsigned long)gFlashDays,
                (unsigned long)savedEpoch, (unsigned long)nvsDays);
  printSerialHelp();
  // 顺手把每句的实际像素宽度打出来，确认都能塞进 128
  for (int i = 0; i < MSG_COUNT; i++) {
    int16_t bx, by; uint16_t bw, bh;
    display.setTextSize(2);
    display.getTextBounds(MESSAGES[i], 0, 0, &bx, &by, &bw, &bh);
    Serial.printf("msg %d width=%u %s\n", i, (unsigned)bw,
                  (int)bw <= SCREEN_WIDTH ? "ok" : "TOO WIDE");
  }
  display.setTextSize(1);

  randomSeed(analogRead(34));

  // 首次上电先亮一会儿，确认屏幕和天数都正常，然后自动熄屏睡觉
  wakeUntil = millis() + FIRST_MS;
  display.ssd1306_command(SSD1306_DISPLAYON);
  awake = true;
}

void loop() {
  // light sleep 期间 millis 继续走，所以天数照旧结算
  uint32_t elapsed = millis() - dayAnchorMillis;
  if (elapsed >= 86400000UL) {
    nvsDays += elapsed / 86400000UL;
    dayAnchorMillis = millis();
    prefs.putUInt("days", nvsDays);
  }

  // 串口校时。放最前面，熄屏时也要能收到。
  pollSerial();

  // 中断里只置标志。真正处理放在这里，避免在 ISR 里做慢操作。
  // 从睡眠醒来时中断可能已经把标志置好，直接读电平作为兜底。
  if (touchFired || digitalRead(TOUCH_PIN) == HIGH) {
    touchFired = false;
    if (millis() - lastTouch > 700) {
      lastTouch = millis();
      wakeUntil = millis() + LIGHT_MS;
      specialUntil = millis() + 6000;
      msgIndex = random(MSG_COUNT);
      lastMsgSwitch = millis();
      if (!awake) {
        display.ssd1306_command(SSD1306_DISPLAYON);
        awake = true;
      }
    }
  }

  if (!awake) {
    // 上电后这段窗口内不进 light sleep，留时间给串口校时。
    // light sleep 会 gate 掉 UART 时钟，睡了就收不到输入了。
    if (millis() < SERIAL_WINDOW_MS) {
      delay(50);
      return;
    }
    // 熄屏睡觉。TTP223 输出高电平时，GPIO 唤醒源会把芯片叫醒。
    esp_light_sleep_start();
    return;
  }

  if (millis() > wakeUntil) {
    // 手指还按着就先不睡。高电平状态下睡着会被立刻叫醒，来回抖。
    if (digitalRead(TOUCH_PIN) == HIGH) {
      wakeUntil = millis() + 500;
      return;
    }
    awake = false;
    display.ssd1306_command(SSD1306_DISPLAYOFF);
    return;
  }

  drawFrame(millis() < specialUntil);

  // 不滚了，每 7 秒换一句
  if (millis() - lastMsgSwitch > 7000 && millis() > specialUntil) {
    lastMsgSwitch = millis();
    msgIndex = (msgIndex + 1) % MSG_COUNT;
  }

  delay(80);
}
