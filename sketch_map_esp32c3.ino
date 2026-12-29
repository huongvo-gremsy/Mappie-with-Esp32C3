#include <Wire.h>
#include <U8g2lib.h>
#include <ChronosESP32.h>

#define DEBUG 0   // 1 = bật log, 0 = tắt hẳn

#if DEBUG
  #define LOG(...) Serial.printf(__VA_ARGS__)
#else
  #define LOG(...)
#endif

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE);
ChronosESP32 watch("Chronos");

volatile bool needRedraw = true;

// ---------- Bỏ dấu tiếng Việt ----------
static int u8len(uint8_t c) {
  return c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4;
}

String removeAccents(const String &s) {
  static const char *from =
    "àáạảãâầấậẩẫăằắặẳẵèéẹẻẽêềếệểễìíịỉĩòóọỏõôồốộổỗơờớợởỡùúụủũưừứựửữỳýỵỷỹđ"
    "ÀÁẠẢÃÂẦẤẬẨẪĂẰẮẶẲẴÈÉẸẺẼÊỀẾỆỂỄÌÍỊỈĨÒÓỌỎÕÔỒỐỘỔỖƠỜỚỢỞỠÙÚỤỦŨƯỪỨỰỬỮỲÝỴỶỸĐ";
  static const char *to =
    "aaaaaaaaaaaaaaaaa" "eeeeeeeeeee" "iiiii" "ooooooooooooooooo" "uuuuuuuuuuu" "yyyyy" "d"
    "AAAAAAAAAAAAAAAAA" "EEEEEEEEEEE" "IIIII" "OOOOOOOOOOOOOOOOO" "UUUUUUUUUUU" "YYYYY" "D";

  String out;
  for (size_t i = 0; i < s.length();) {
    int n = u8len((uint8_t)s[i]);
    if (n == 1) { out += s[i]; i++; continue; }
    char found = 0;
    const char *p = from;
    const char *q = to;
    while (*p) {
      int m = u8len((uint8_t)*p);
      if (m == n && strncmp(p, s.c_str() + i, n) == 0) { found = *q; break; }
      p += m;
      q++;
    }
    out += found ? found : '?';
    i += n;
  }
  return out;
}

// ---------- Vẽ icon 48x48 (1 bit, bit cao trước) ----------
void drawIcon(int x0, int y0, const uint8_t *icon, bool invert = false) {
  for (int y = 0; y < 48; y++) {
    for (int x = 0; x < 48; x++) {
      bool on = icon[y * 6 + (x >> 3)] & (0x80 >> (x & 7));
      if (on != invert) u8g2.drawPixel(x0 + x, y0 + y);
    }
  }
}

// ---------- Ngắt dòng theo từ ----------
bool wrapText(const String &text, int maxW, int maxLines, String *lines, int &n) {
  n = 0;
  String cur = "";
  int start = 0;
  while (start <= (int)text.length()) {
    int sp = text.indexOf(' ', start);
    String word = (sp < 0) ? text.substring(start) : text.substring(start, sp);
    start = (sp < 0) ? text.length() + 1 : sp + 1;
    if (word.length() == 0) continue;
    if (u8g2.getStrWidth(word.c_str()) > maxW) return false;
    String test = cur.length() ? cur + " " + word : word;
    if (u8g2.getStrWidth(test.c_str()) <= maxW) {
      cur = test;
    } else {
      if (n >= maxLines) return false;
      lines[n++] = cur;
      cur = word;
    }
  }
  if (cur.length()) {
    if (n >= maxLines) return false;
    lines[n++] = cur;
  }
  return true;
}

// ---------- Tên đường: font to nhất mà vừa ----------
void drawRoadText(int x, int yFirst, int maxW, const String &text) {
  const uint8_t *fonts[] = { u8g2_font_helvB10_tf, u8g2_font_7x13B_tf,
                             u8g2_font_6x12_tf,    u8g2_font_5x8_tf };
  const int lineH[]    = { 13, 13, 11, 9 };
  const int maxLines[] = {  2,  2,  3, 3 };
  String lines[4];
  int n = 0;
  for (int f = 0; f < 4; f++) {
    u8g2.setFont(fonts[f]);
    if (wrapText(text, maxW, maxLines[f], lines, n) || f == 3) {
      for (int i = 0; i < n; i++) {
        u8g2.drawStr(x, yFirst + i * lineH[f], lines[i].c_str());
      }
      return;
    }
  }
}

// ---------- Callback ----------
void connectionCallback(bool state) {
  Serial.println(state ? ">> BLE CONNECTED" : ">> BLE DISCONNECTED");
  needRedraw = true;
}

void configCallback(Config config, uint32_t a, uint32_t b) {
  Serial.printf(">> CONFIG type=%d a=%u b=%u\n", (int)config, a, b);
  needRedraw = true;
}

void notificationCallback(Notification n) {
  Serial.println(">> NOTIFICATION");
  Serial.printf("   app=[%s] title=[%s] msg=[%s]\n",
    n.app.c_str(), n.title.c_str(), n.message.c_str());
}

bool hasNavData(const Navigation &nav) {
  return nav.active || nav.isNavigation;
}

// ---------- Vẽ màn hình ----------
void drawScreen() {
  Navigation nav = watch.getNavigation();
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x12_tf);

  if (!watch.isConnected()) {
    u8g2.drawStr(10, 32, "Cho ket noi Chronos...");
  } else if (!hasNavData(nav)) {
    u8g2.drawStr(10, 22, "Da ket noi");
    u8g2.drawStr(10, 38, "Cho du lieu Maps...");
  } else {
    if (nav.hasIcon) drawIcon(0, 0, nav.icon);

    // Chữ to: Chronos thường để title rỗng, khoảng cách nằm ở distance
    String big = nav.title.length() ? nav.title : nav.distance;
    u8g2.setFont(u8g2_font_helvB10_tf);
    u8g2.drawStr(52, 12, removeAccents(big).c_str());

    String road = removeAccents(nav.directions);
    if (road.length() == 0) road = removeAccents(nav.title);
    drawRoadText(52, 30, 76, road);

    u8g2.setFont(u8g2_font_5x8_tf);
    String bottom = removeAccents(nav.eta);
    if (nav.title.length() && nav.distance.length()) {
      bottom = removeAccents(nav.distance) + " " + bottom;
    }
    u8g2.drawStr(0, 63, bottom.substring(0, 25).c_str());
  }
  u8g2.sendBuffer();
}

void setup() {
  #if DEBUG
    Serial.begin(115200);
  #endif
  Wire.begin(8, 9);
  u8g2.setBusClock(400000);   // 400 kHz
  u8g2.begin();

  watch.setConnectionCallback(connectionCallback);
  watch.setConfigurationCallback(configCallback);
  watch.setNotificationCallback(notificationCallback);
  watch.begin();

  drawScreen();
}

void loop() {
  watch.loop();
  static unsigned long last = 0;
  unsigned long now = millis();
  if ((needRedraw && now - last > 100) || now - last > 500) {
    needRedraw = false;
    last = now;
    drawScreen();
  }
}