// OLED 诊断脚本 · 只在排查黑屏时用
// 烧进去后：打开串口监视器(115200)看输出，屏应该全白全黑交替闪。
// 查完换回 gift.ino 烧录，这个不用留在板子里。

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

Adafruit_SSD1306 d1(128, 64, &Wire, -1);
Adafruit_SSD1306 d2(128, 64, &Wire, -1);
Adafruit_SSD1306 *screen = NULL;

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("=== OLED diagnostic ===");

  // 用代码里同一对脚：SDA=21, SCL=22
  Wire.begin(21, 22);
  Serial.println("Scanning I2C  SDA=21 SCL=22");

  byte found = 0;
  for (byte a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.print("  device found: 0x");
      if (a < 16) Serial.print('0');
      Serial.println(a, HEX);
      found++;
    }
  }
  if (found == 0) {
    Serial.println("  NO DEVICE -> check VCC/GND/SDA/SCL wiring");
  } else {
    Serial.println("  Use the address above for OLED_ADDR in gift.ino");
  }

  if (d1.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED OK at 0x3C");
    screen = &d1;
  } else if (d2.begin(SSD1306_SWITCHCAPVCC, 0x3D)) {
    Serial.println("OLED OK at 0x3D -> change OLED_ADDR in gift.ino to 0x3D");
    screen = &d2;
  } else {
    Serial.println("OLED begin FAILED on both 0x3C and 0x3D");
  }

  if (screen) {
    screen->fillScreen(SSD1306_WHITE);
    screen->display();
    delay(800);
    screen->fillScreen(SSD1306_BLACK);
    screen->display();
  }
}

void loop() {
  if (!screen) { delay(2000); return; }
  static bool white = true;
  white = !white;
  screen->fillScreen(white ? SSD1306_WHITE : SSD1306_BLACK);
  screen->display();
  delay(700);
}
