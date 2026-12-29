#include <FS.h>
#include <SPI.h>
#include <SD.h>
#include <M5Cardputer.h>
#include <AnimatedGIF.h>
#include <Preferences.h>
#include <AudioFileSourceSD.h>
#include <AudioGeneratorMP3.h>
#include <AudioGeneratorWAV.h>
#include <AudioGeneratorFLAC.h>
#include <AudioGeneratorAAC.h>
#include <AudioOutput.h>
#include <codec-shine.h>
#include <vector>
#include <algorithm>
#include <WiFi.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <driver/gpio.h>
#include <esp_sleep.h>
#include <esp_wifi.h>

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

M5Canvas cv(&M5Cardputer.Display);
Preferences prefs;
bool sdOk = false;
int rot = 1, volume = 10;   // VOLS[4] -- default to 4/15
// The speaker squares this number, so the steps are tiny at the quiet end
const int VOLS[] = {0, 3, 5, 7, 10, 14, 19, 26, 35, 47, 63, 84, 112, 150, 200, 255};
int volLevel() {   // 0 to 15
  int i = 0;
  while (i < 15 && VOLS[i] < volume) i++;
  return i;
}
void stepVolume(int d) { volume = VOLS[constrain(volLevel() + d, 0, 15)]; }

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
// dims a 565 color toward black, for a muted glow fill instead of a flat full-bright one
uint16_t shade(uint16_t c, float f) {
  return rgb((uint8_t)(((c >> 8) & 0xF8) * f), (uint8_t)(((c >> 3) & 0xFC) * f), (uint8_t)((c << 3) * f));
}
uint16_t BG, CARD, DIM, UI_PINK, UI_GOLD, CYAN_, LIME, UI_PURPLE, UI_BLUE, UI_ORANGE, UI_SAND, UI_MINT;

struct Theme { const char* name; uint16_t bg, card, dim, c[9]; };
// c: pink, gold, cyan, lime, purple, blue, orange, sand, mint
const Theme THEMES[] = {
  {"Classic",  rgb(14, 14, 28), rgb(34, 34, 62), rgb(140, 140, 175),
   {rgb(255, 80, 140), rgb(255, 195, 70), rgb(60, 210, 240), rgb(130, 230, 110), rgb(180, 130, 255),
    rgb(100, 170, 255), rgb(255, 140, 90), rgb(240, 215, 120), rgb(120, 225, 200)}},
  {"Graphite", rgb(18, 18, 20), rgb(48, 48, 52), rgb(140, 140, 146),
   {rgb(200, 200, 206), rgb(228, 228, 232), rgb(180, 186, 194), rgb(214, 218, 214), rgb(188, 186, 200),
    rgb(168, 176, 190), rgb(206, 198, 192), rgb(236, 232, 222), rgb(194, 208, 204)}},
  {"Berry",    rgb(32, 10, 28), rgb(66, 24, 56), rgb(190, 135, 170),
   {rgb(255, 90, 160), rgb(255, 170, 190), rgb(235, 130, 235), rgb(255, 140, 200), rgb(200, 130, 255),
    rgb(170, 150, 255), rgb(255, 130, 130), rgb(255, 200, 215), rgb(230, 160, 220)}},
  {"Ocean",    rgb(6, 20, 34), rgb(16, 44, 68), rgb(120, 160, 190),
   {rgb(90, 190, 255), rgb(150, 225, 240), rgb(50, 215, 225), rgb(100, 235, 200), rgb(140, 165, 255),
    rgb(80, 160, 245), rgb(110, 205, 220), rgb(190, 230, 225), rgb(130, 240, 220)}},
  {"Forest",   rgb(12, 24, 16), rgb(30, 52, 36), rgb(135, 165, 135),
   {rgb(240, 150, 130), rgb(225, 200, 100), rgb(125, 205, 165), rgb(160, 225, 100), rgb(175, 190, 130),
    rgb(120, 185, 170), rgb(230, 160, 90), rgb(215, 205, 150), rgb(145, 230, 170)}},
  {"Sunset",   rgb(34, 14, 20), rgb(68, 32, 40), rgb(190, 145, 140),
   {rgb(255, 130, 55), rgb(255, 190, 80), rgb(255, 150, 120), rgb(255, 215, 110), rgb(220, 130, 200),
    rgb(255, 130, 160), rgb(255, 140, 60), rgb(250, 215, 160), rgb(255, 175, 140)}},
  {"Lavender", rgb(22, 18, 40), rgb(48, 40, 78), rgb(160, 150, 195),
   {rgb(240, 150, 215), rgb(245, 210, 160), rgb(160, 190, 255), rgb(185, 230, 190), rgb(190, 155, 255),
    rgb(150, 165, 250), rgb(240, 170, 180), rgb(225, 210, 245), rgb(170, 220, 230)}},
};
const int THEME_COUNT = sizeof(THEMES) / sizeof(THEMES[0]);
void applyTheme(int i) {
  const Theme& t = THEMES[constrain(i, 0, THEME_COUNT - 1)];
  BG = t.bg; CARD = t.card; DIM = t.dim;
  uint16_t* dst[] = {&UI_PINK, &UI_GOLD, &CYAN_, &LIME, &UI_PURPLE, &UI_BLUE, &UI_ORANGE, &UI_SAND, &UI_MINT};
  for (int k = 0; k < 9; k++) *dst[k] = t.c[k];
}

int bright = 30, sleepSec = 60, gain = 4, accent = 0, zone = 0;
String ssid, wpass;
bool h12 = false;
bool batPct = false;   // number beside the battery icon
bool arcMenu = true;   // false: classic one-card menu, true: the list-with-recents menu (default)
// which animation plays in the clock corner before Wi-Fi/weather are set up
const char* IDLE_SCENES[] = {"Garden", "Constellation", "Solar System", "Fireflies", "Bubbles"};
const int IDLE_SCENE_COUNT = sizeof(IDLE_SCENES) / sizeof(IDLE_SCENES[0]);
int idleSceneSel = 1;   // Constellation by default
int napMin = 10;       // minutes idle before deep sleep, 0 = never
const int SLEEPS[] = {0, 30, 60, 120, 300};
// finer steps near the dim end, coarser near full brightness -- a flat step size either
// jumps too far near "off" or takes forever to reach 255
const int BRI_LEVELS[] = {10, 15, 20, 30, 45, 65, 90, 120, 160, 205, 255};
const int N_BRI = sizeof(BRI_LEVELS) / sizeof(BRI_LEVELS[0]);
// the 4 US zones (DST-aware) plus a full UTC-12..+14 fixed-offset range, so anyone outside
// the US has a real option instead of having to fudge one of the US zones (which, on top of
// usually being the wrong offset, also carries US DST rules they don't want)
const char* ZONES[] = {"PST8PDT,M3.2.0,M11.1.0", "MST7MDT,M3.2.0,M11.1.0", "CST6CDT,M3.2.0,M11.1.0", "EST5EDT,M3.2.0,M11.1.0",
  "<-12>12", "<-11>11", "<-10>10", "<-9>9", "<-8>8", "<-7>7", "<-6>6", "<-5>5", "<-4>4", "<-3>3", "<-2>2", "<-1>1", "UTC0",
  "<+1>-1", "<+2>-2", "<+3>-3", "<+4>-4", "<+5>-5", "<+6>-6", "<+7>-7", "<+8>-8", "<+9>-9", "<+10>-10", "<+11>-11", "<+12>-12", "<+13>-13", "<+14>-14"};
const char* ZNAMES[] = {"Pacific", "Mountain", "Central", "Eastern",
  "UTC-12", "UTC-11", "UTC-10", "UTC-9", "UTC-8", "UTC-7", "UTC-6", "UTC-5", "UTC-4", "UTC-3", "UTC-2", "UTC-1", "UTC+0",
  "UTC+1", "UTC+2", "UTC+3", "UTC+4", "UTC+5", "UTC+6", "UTC+7", "UTC+8", "UTC+9", "UTC+10", "UTC+11", "UTC+12", "UTC+13", "UTC+14"};
const int ZONE_COUNT = sizeof(ZONES) / sizeof(ZONES[0]);
volatile bool timeOk = false;
void onTimeSync(struct timeval*) { timeOk = true; }
bool clockSet() { return timeOk; }
String stamp(const char* fmt, time_t t = 0) {
  if (!t) t = time(nullptr);
  char b[24];
  strftime(b, sizeof(b), fmt, localtime(&t));
  String r = b;
  return r;
}

// music runs in the background; these are used all over
volatile bool mActive = false, mPaused = false;
void musicStop();
void wifiOff();       // quick teardown: disconnects and turns the radio off, nothing more
void wifiOffDeep();   // same, but also fully releases the driver's internal buffers (see definition) -- slower to reconnect after
void musicPoll();

// Constant clicking on every single play/stop is worse than an occasional hum -- so the
// codec is brought up once (ensureSpeaker(), below) and left running for the whole session,
// same as EMBER (another firmware for this board) does. audioOff() is kept only for the one
// spot that genuinely needs a full power-down: after a recording, which hums loudly and
// permanently if the codec is left powered. Everywhere else, leaving it on is the right call.
bool speakerOn = false;
void ensureSpeaker() {
  if (speakerOn) return;
  M5Cardputer.Speaker.begin();
  speakerOn = true;
}
void audioOff() {
  speakerOn = false;
  M5Cardputer.Speaker.end();
  auto reg = [](uint8_t r, uint8_t v) { M5.In_I2C.writeRegister8(0x18, r, v, 100000); };
  reg(0x32, 0x00);   // mute
  reg(0x12, 0x02);   // DAC off
  reg(0x13, 0x00);   // headphone driver off
  reg(0x0D, 0xFC);   // analog power off
  reg(0x00, 0x1F);   // reset
  delay(20);
  reg(0x00, 0x00);
}

bool mountSD() {
  // the LoRa cap shares the SD card's SPI bus: hold its chip select high so it stays quiet
  pinMode(5, OUTPUT);
  digitalWrite(5, HIGH);
  SPI.begin(40, 39, 14, 12);
  for (uint32_t hz : {20000000, 4000000, 1000000}) {
    SD.end();
    if (SD.begin(12, SPI, hz)) {
      SD.mkdir("/rec");
      SD.mkdir("/notes");
      SD.mkdir("/music");
      SD.mkdir("/images");
      return sdOk = true;
    }
    delay(100);
  }
  return sdOk = false;
}

// background clock sync, so startup never waits on Wi-Fi
bool syncing = false, ntpStarted = false;
uint32_t syncStart = 0;
int syncTries = 0;
void startSync() {
  if (!ssid.length() || WiFi.getMode() != WIFI_OFF) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), wpass.c_str());
  syncing = true;
  ntpStarted = false;
  syncStart = millis();
  syncTries++;
}
bool atHome = true;
void refreshHomeWeather();
void pollSync() {
  if (!syncing) return;
  if (!ntpStarted && WiFi.status() == WL_CONNECTED) {
    configTzTime(ZONES[zone], "pool.ntp.org");
    ntpStarted = true;
  }
  if (clockSet() || millis() - syncStart > 30000) {
    syncing = false;
    if (clockSet() && atHome) refreshHomeWeather();
    wifiOff();
  }
}

// ---------- screenshot ----------
void saveShot() {
  auto& d = M5Cardputer.Display;
  bool ok = false;
  if (sdOk) {
    SD.mkdir("/screenshots");
    String path;
    if (clockSet()) path = "/screenshots/shot_" + stamp("%y%m%d_%H%M%S") + ".bmp";
    for (int i = 1; !path.length() || SD.exists(path); i++) path = "/screenshots/shot" + String(i) + ".bmp";
    File f = SD.open(path, FILE_WRITE);
    if (f) {
      uint8_t h[54] = {'B', 'M'};
      auto put = [&](int at, uint32_t v) { memcpy(h + at, &v, 4); };
      put(2, 54 + 720 * 135); put(10, 54); put(14, 40); put(18, 240); put(22, 135);
      h[26] = 1; h[28] = 24;
      ok = f.write(h, 54) == 54;
      uint8_t row[720];
      for (int y = 134; y >= 0 && ok; y--) {   // BMP rows go bottom to top
        for (int x = 0; x < 240; x++) {
          uint16_t c = cv.readPixel(x, y);
          row[x * 3] = (c & 0x1F) << 3;
          row[x * 3 + 1] = ((c >> 5) & 0x3F) << 2;
          row[x * 3 + 2] = (c >> 11) << 3;
        }
        ok = f.write(row, 720) == 720;
      }
      f.close();
    }
  }
  // banner goes straight to the display, so the screen underneath is unchanged
  d.fillRoundRect(60, 52, 120, 30, 8, ok ? 0x07E0 : 0xF800);
  d.setTextSize(1);
  d.setTextColor(0x0000);
  d.setCursor(ok ? 72 : 69, 63);
  d.print(ok ? "Screenshot saved" : "Screenshot failed");
  delay(600);
  cv.pushSprite(0, 0);
}

// ---------- battery ----------
bool batLow = false, batCrit = false;
void pollBattery() {
  static uint32_t at = 0;
  static int low = 0, crit = 0;
  if (millis() - at < 5000) return;
  at = millis();
  if (M5Cardputer.Power.getBatteryVoltage() < 2500) return;   // no usable reading
  int level = M5Cardputer.Power.getBatteryLevel();
  // three readings in a row, so a brief voltage dip doesn't count
  low = level <= 15 ? min(low + 1, 3) : 0;
  crit = level <= 5 ? min(crit + 1, 3) : 0;
  batLow = low == 3;
  batCrit = crit == 3;
}

// ---------- power ----------
int busy = 0;   // above 0 while something must not be slowed down or put to sleep
struct Busy { Busy() { busy++; } ~Busy() { busy--; } };
bool songPlaying();   // in the music section
void saveSettings() {
  prefs.putInt("bri", bright); prefs.putInt("slp", sleepSec); prefs.putInt("vol", volume);
  prefs.putInt("gain", gain); prefs.putInt("theme", accent); prefs.putInt("zone", zone);
  prefs.putBool("h12", h12); prefs.putBool("batpct", batPct); prefs.putInt("nap", napMin);
  prefs.putString("ssid", ssid); prefs.putString("wpass", wpass);
  prefs.putBool("arcmenu", arcMenu);
  prefs.putInt("idlescene", idleSceneSel);
}
bool keysReset = false;   // tells readKeys to forget which keys were down
// The keyboard chip queues key presses while we're busy: read them all and drop them.
// Its interrupt pin (11) stays low while key events are waiting.
void flushKeys() {
  for (int i = 0; i < 64 && (i < 4 || digitalRead(11) == LOW); i++) {
    M5Cardputer.update();
    delay(2);
  }
  M5Cardputer.Keyboard.isChange();
  keysReset = true;
}
// Light sleep until G0 is pressed. BreeOS pauses and carries on rather than
// restarting, so a launcher or bootloader never gets in the way.
void napUntilG0() {
  saveSettings();
  audioOff();
  wifiOff();
  M5Cardputer.Display.setBrightness(0);
  M5Cardputer.Display.sleep();
  gpio_sleep_sel_dis(GPIO_NUM_38);   // the backlight pin stays low during sleep
  gpio_wakeup_enable(GPIO_NUM_0, GPIO_INTR_LOW_LEVEL);
  esp_sleep_enable_gpio_wakeup();
  esp_light_sleep_start();
  gpio_wakeup_disable(GPIO_NUM_0);
  gpio_set_intr_type(GPIO_NUM_0, GPIO_INTR_DISABLE);
  while (digitalRead(0) == LOW) delay(10);   // so this press isn't a screenshot
  flushKeys();   // drop anything typed during sleep
  M5Cardputer.Display.wakeup();
  M5Cardputer.Display.setBrightness(bright);
  if (mActive) {   // a paused song needs the speaker back
    ensureSpeaker();
    M5Cardputer.Speaker.setVolume(volume);
  }
}

// ---------- input ----------
struct Key { char c = 0; bool enter = false, del = false, esc = false, up = false, down = false, left = false, right = false; bool tab = false; };

std::vector<Key> readKeys(bool typing) {
  static std::vector<char> prev;
  static bool pe, pd, pt;
  std::vector<Key> out;
  if (keysReset) { keysReset = false; prev.clear(); pe = pd = pt = false; }
  M5Cardputer.update();
  pollSync();
  pollBattery();
  musicPoll();
  if (M5Cardputer.BtnA.wasClicked()) saveShot();
  // screen off after 60 s without a key press; the key that wakes it does nothing else
  static uint32_t lastKey = 0;
  static bool asleep = false;
  bool changed = M5Cardputer.Keyboard.isChange(), woke = false;
  if (changed && M5Cardputer.Keyboard.isPressed()) {
    lastKey = millis();
    if (asleep) { asleep = false; woke = true; M5Cardputer.Display.setBrightness(bright); }
  } else if (!asleep && sleepSec && millis() - lastKey > sleepSec * 1000UL) {
    asleep = true;
    M5Cardputer.Display.setBrightness(0);
  }
  bool working = busy > 0 || syncing || songPlaying();
  static uint32_t idleFrom = 0;
  if (working || (changed && M5Cardputer.Keyboard.isPressed())) idleFrom = millis();
  if (napMin && millis() - idleFrom > napMin * 60000UL) {
    napUntilG0();
    asleep = false;
    lastKey = idleFrom = millis();
    return out;
  }
  // slower processor while the screen is off and nothing is going on
  static bool slow = false;
  if ((asleep && !working) != slow) {
    slow = !slow;
    setCpuFrequencyMhz(slow ? 80 : 240);
  }
  if (slow) delay(40);   // check the keys less often
  if (!changed) return out;
  auto s = M5Cardputer.Keyboard.keysState();
  for (char c : s.word) {
    if (std::find(prev.begin(), prev.end(), c) != prev.end()) continue;
    Key k;
    if (!typing || s.fn) {
      if (c == ';') k.up = true;
      else if (c == '.') k.down = true;
      else if (c == ',') k.left = true;
      else if (c == '/') k.right = true;
      else if (c == '`') k.esc = true;
      else if (!s.fn) k.c = c;
    } else if (c == '`') k.esc = true; else k.c = c;
    out.push_back(k);
  }
  Key k;
  k.enter = s.enter && !pe; k.del = s.del && !pd; k.tab = s.tab && !pt;
  if (k.enter || k.del || k.tab) out.push_back(k);
  prev.assign(s.word.begin(), s.word.end());
  pe = s.enter; pd = s.del; pt = s.tab;
  if (woke) out.clear();
  return out;
}

// ---------- UI ----------
void text(const String& s, int x, int y, uint16_t color, int size = 1) {
  cv.setTextSize(size);
  cv.setTextColor(color);
  cv.setCursor(x, y);
  cv.print(s);
}
// a little meter on a dark pill, so it reads on every theme color -- lit in the current
// accent instead of a stock green/yellow, red reserved for an actual low-battery warning
// a blocky 3-segment readout instead of a smooth analog fill -- reads more like a
// digital gauge on a piece of hardware than a phone-style battery meter
void batteryIcon(uint16_t accent) {
  int bat = constrain((int)M5Cardputer.Power.getBatteryLevel(), 0, 100);
  uint16_t red = rgb(235, 60, 60);
  uint16_t lit = batLow || bat <= 15 ? red : accent;
  cv.drawRoundRect(202, 8, 24, 9, 2, batLow ? red : (uint16_t)WHITE);
  cv.fillRect(226, 10, 2, 5, batLow ? red : (uint16_t)WHITE);
  int segs = bat > 66 ? 3 : bat > 33 ? 2 : bat > 5 ? 1 : 0;
  // unlit segments are a dark shade of the lit color itself (not the theme's DIM slot,
  // which isn't guaranteed to read as dark against every accent) so spent vs. remaining
  // always has real contrast whatever theme is active
  for (int k = 0; k < 3; k++) cv.fillRect(205 + k * 7, 10, 5, 5, k < segs ? lit : shade(lit, 0.12f));
}
void frame(const String& title, uint16_t accent, const char* hint) {
  cv.fillSprite(BG);
  cv.drawRoundRect(0, 0, 240, 135, 8, accent);
  cv.drawRoundRect(1, 1, 238, 133, 7, accent);
  // a clean, flat top bar: text sits right on the background, with a thin divider underneath
  if (clockSet()) {
    String t = stamp(h12 ? "%I:%M %p" : "%H:%M");
    if (h12 && t[0] == '0') t.remove(0, 1);
    text(t, 9, 8, accent);
  }
  if (title.length()) text(title, min(120 - (int)title.length() * 3, (batPct ? 168 : 195) - (int)title.length() * 6), 8, WHITE);
  if (batPct) {
    String pct = String(constrain((int)M5Cardputer.Power.getBatteryLevel(), 0, 100)) + "%";
    text(pct, 195 - pct.length() * 6, 8, DIM);
  }
  batteryIcon(accent);
  text(hint, max(6, (240 - (int)strlen(hint) * 6) / 2), 123, DIM);
}
void show() { cv.pushSprite(0, 0); }
void toast(const String& msg, uint16_t color = UI_GOLD) {
  cv.fillRoundRect(14, 48, 212, 38, 8, CARD);
  cv.drawRoundRect(14, 48, 212, 38, 8, color);
  int nl = msg.indexOf('\n');
  if (nl < 0) {
    text(msg, max(18, 120 - (int)msg.length() * 3), 63, WHITE);
  } else {
    String l1 = msg.substring(0, nl), l2 = msg.substring(nl + 1);
    text(l1, max(18, 120 - (int)l1.length() * 3), 56, WHITE);
    text(l2, max(18, 120 - (int)l2.length() * 3), 68, WHITE);
  }
  show();
  delay(1100);
}
bool confirmDelete(const char* msg = "Delete this file?") {
  cv.fillRoundRect(30, 40, 180, 56, 8, CARD);
  cv.drawRoundRect(30, 40, 180, 56, 8, UI_PINK);
  text(msg, 120 - strlen(msg) * 3, 52, WHITE);
  text("Enter = yes    ` = no", 57, 76, DIM);
  show();
  while (true) {
    for (auto& k : readKeys(false)) {
      if (k.enter) return true;
      if (k.esc || k.del) return false;
    }
    delay(10);
  }
}

// Returns false if cancelled with `
bool prompt(const String& title, String& value, int maxLen) {
  String v = value;
  while (true) {
    frame(title, CYAN_, "Enter ok    ` cancel");
    cv.drawRoundRect(8, 52, 224, 22, 6, CYAN_);
    text(v.substring(max(0, (int)v.length() - 34)) + "_", 14, 59, WHITE);
    show();
    for (auto& k : readKeys(true)) {
      if (k.esc) return false;
      if (k.enter) { value = v; return true; }
      if (k.del && v.length()) v.remove(v.length() - 1);
      if (k.c && (int)v.length() < maxLen) v += k.c;
    }
    delay(10);
  }
}
// ---------- files ----------
struct Item { String path, label, info; time_t when; };
std::vector<Item> scan(const char* dir, bool notes) {
  std::vector<Item> v;
  File d = SD.open(dir);
  if (!d) return v;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    if (!f.isDirectory() && !n.startsWith(".")) {
      Item it;
      it.path = String(dir) + "/" + n;
      it.label = n.substring(0, n.lastIndexOf('.'));
      it.when = f.getLastWrite();
      bool dated = it.when > 1700000000;
      if (!notes && dated && n.startsWith("memo")) it.label = stamp(h12 ? "%b %d %Y  %I:%M %p" : "%b %d %Y  %H:%M", it.when);
      if (notes && dated) it.info = stamp("%b %d, %Y", it.when);
      if (notes && n.startsWith("note")) {
        String first = f.readStringUntil('\n');
        if (first.length()) it.label = first.substring(0, 28);
      } else if (!notes) {
        int sec = f.size() / 8000;   // 64 kbps
        char b[8];
        snprintf(b, sizeof(b), "%d:%02d", sec / 60, sec % 60);
        it.info = b;
      }
      if (notes && it.label.length() > 21) it.label.remove(21);
      v.push_back(it);
    }
    f.close();
  }
  std::sort(v.begin(), v.end(), [](const Item& a, const Item& b) { return a.when != b.when ? a.when > b.when : strcmp(a.path.c_str(), b.path.c_str()) > 0; });
  return v;
}
String nextName(const char* dir, const char* prefix, const char* ext) {
  char p[48];
  if (clockSet()) {
    String n = String(dir) + "/" + prefix + "_" + stamp("%y%m%d_%H%M%S") + "." + ext;
    if (!SD.exists(n)) return n;
  }
  for (int i = 1; i < 1000; i++) {
    snprintf(p, sizeof(p), "%s/%s%03d.%s", dir, prefix, i, ext);
    if (!SD.exists(p)) return p;
  }
  return "";
}

// ---------- record ----------
constexpr int RATE = 32000, FRAME = 1152;
int16_t pcm[4][FRAME];
void record() {
  Busy working;
  if (batCrit) return toast("Battery too low to record", UI_PINK);
  String path = nextName("/rec", "memo", "mp3");
  if (!path.length()) return toast("Memo folder is full", UI_PINK);
  shine_config_t c;
  shine_set_config_mpeg_defaults(&c.mpeg);
  c.wave.channels = PCM_MONO;
  c.wave.samplerate = RATE;
  c.mpeg.mode = MONO;
  c.mpeg.bitr = 64;
  // The encoder needs about 90 KB in one piece, so free what we can first
  musicStop();
  wifiOffDeep();
  syncing = false;
  struct SmallScreen {   // puts the full-colour screen buffer back on the way out
    bool on = false;
    ~SmallScreen() {
      if (!on) return;
      cv.deleteSprite();
      cv.setColorDepth(16);
      cv.createSprite(240, 135);
    }
  } small;
  shine_t enc = shine_initialise(&c);
  if (!enc) {            // still too tight: record with a half-size screen buffer
    cv.deleteSprite();
    enc = shine_initialise(&c);
    cv.setColorDepth(8);
    cv.createSprite(240, 135);
    small.on = true;
  }
  if (!enc) return toast("Out of memory\nFree " + String(ESP.getFreeHeap() / 1024) + "KB  Blk " +
                         String(ESP.getMaxAllocHeap() / 1024) + "KB", UI_PINK);
  File f = SD.open(path, FILE_WRITE);
  if (!f) { shine_close(enc); return toast("Can't write to SD", UI_PINK); }

  if (!M5Cardputer.Mic.begin()) {
    f.close(); shine_close(enc); audioOff();
    return toast("Mic failed to start", UI_PINK);
  }
  uint32_t start = millis(), drawn = 0, count = 0;
  int w = 0, n = 0, peak = 0, h = 0;
  int wave[36] = {0};
  bool stop = false, bad = false, paused = false;
  uint32_t frames = 0;
  while (!stop && !bad) {
    if (M5Cardputer.Mic.record(pcm[w], FRAME, RATE)) {
      if (++count > 2 && !paused) {
        frames++;
        int16_t* done = pcm[(w + 2) % 4]; for (int i = 0; i < FRAME; i++) done[i] = constrain(done[i] * gain, -32767, 32767);
        for (int i = 0; i < FRAME; i += 8) peak = max(peak, abs((int)done[i]));
        unsigned char* d = shine_encode_buffer_interleaved(enc, done, &n);
        if (n > 0 && f.write(d, n) != (size_t)n) bad = true;
      }
      w = (w + 1) % 4;
    }
    for (auto& k : readKeys(false)) {
      if (k.enter || k.esc) stop = true;
      if (k.c == ' ') paused = !paused;
      int d = k.right - k.left;
      if (d) { gain = constrain(gain + d, 1, 8); prefs.putInt("gain", gain); }
    }
    if (batCrit) stop = true;   // save while there is still power
    if (millis() - drawn > 100) {
      drawn = millis();
      wave[h] = min(40, peak / 300 + 2);
      h = (h + 1) % 36;
      peak = 0;
      uint32_t s = (uint64_t)frames * FRAME / RATE;
      char t[8];
      snprintf(t, sizeof(t), "%02lu:%02lu", s / 60, s % 60);
      frame(paused ? "Paused" : "", UI_PINK, ", / mic   Space pause   Enter save");
      if ((millis() / 500) % 2) cv.fillCircle(52, 45, 6, UI_PINK);
      text(t, 75, 35, WHITE, 3);
      text("Mic " + String(gain) + "x", 185, 35, UI_GOLD);
      for (int i = 0; i < 36; i++) {
        int a = wave[(h + i) % 36];
        cv.fillRoundRect(13 + i * 6, 90 - a / 2 - 1, 4, a + 2, 2, i % 2 ? UI_PINK : UI_GOLD);
      }
      show();
    }
  }
  M5Cardputer.Mic.end();
  unsigned char* d = shine_flush(enc, &n);
  if (n > 0) f.write(d, n);
  shine_close(enc);
  f.close();
  // recording is the one case that still needs the full teardown (see note above audioOff())
  audioOff();
  // bring the speaker straight back up so the next play/music press doesn't have to begin()
  // the codec cold and click a second time, later, on its own
  ensureSpeaker();
  M5Cardputer.Speaker.setVolume(volume);
  toast(bad ? "SD write failed" : batCrit ? "Low battery: memo saved" : "Memo saved", bad ? UI_PINK : LIME);
}

// ---------- play ----------
// the current playback peak level, written by the music task (Out::flush(), below) and
// read by the UI task for the corner visualizer -- same cross-core sharing style already
// used for mActive/mPaused elsewhere in this file. Deliberately just the one live number,
// not a rolling history: a history buffer drawn across several cells scrolls new data in
// at one edge, which reads as laggy. Every cell reacting to the same current number (each
// with its own smoothing, see sceneVisualizer() below) feels instant instead.
volatile uint8_t curLevel = 0;
const int VIS_BARS = 12;
class Out : public AudioOutput {
  int16_t buf[3][1536];
  int n = 0, i = 0, peak = 0;
 public:
  bool begin() override { n = 0; return true; }
  bool ConsumeSample(int16_t s[2]) override {
    if (n >= 1536) { flush(); return false; }   // the decoder offers this sample again
    int16_t c[2] = {s[0], s[1]};
    MakeSampleStereo16(c);
    int16_t m = ((int32_t)c[0] + c[1]) / 2;
    buf[i][n++] = m;
    peak = max(peak, abs((int)m));
    return true;
  }
  void flush() override {
    if (n) M5Cardputer.Speaker.playRaw(buf[i], n, hertz, false, 1, 0);
    // decoded music swings much closer to full digital scale than mic input does, so the
    // recorder's /300 divisor was pinning this near max almost constantly -- scaled way down
    // so the full 0-46 range actually gets used and quiet/loud passages read as different
    curLevel = constrain(peak / 700, 0, 46);
    peak = 0;
    i = (i + 1) % 3;
    n = 0;
  }
  bool stop() override { flush(); return true; }
};

String clockTime(int sec) {
  char t[10];
  snprintf(t, sizeof(t), "%d:%02d", sec / 60, sec % 60);
  return t;
}
void drawTape(const String& title, float progress, int sec, int total, bool paused, float angle) {
  uint16_t a = paused ? UI_GOLD : LIME;
  frame(paused ? "Paused" : "", a, "Space pause  , / skip  ` stop");
  // cassette body and label
  cv.fillRoundRect(36, 26, 168, 64, 8, CARD);
  cv.drawRoundRect(36, 26, 168, 64, 8, a);
  cv.fillRoundRect(42, 30, 156, 16, 4, WHITE);
  text(title.substring(0, 25), 120 - min(25, (int)title.length()) * 3, 34, BG);
  cv.fillRoundRect(52, 51, 136, 33, 16, BG);
  // spinning reels
  for (int x : {70, 170}) {
    cv.fillCircle(x, 67, 13, WHITE);
    cv.fillCircle(x, 67, 5, BG);
    for (int k = 0; k < 3; k++) {
      float r = angle + k * 2.094f;
      cv.fillCircle(x + (int)(cosf(r) * 9), 67 + (int)(sinf(r) * 9), 2, UI_PINK);
    }
  }
  // tape window: bouncing bars
  for (int k = 0; k < 7; k++) {
    int h = paused ? 3 : 4 + (int)(fabsf(sinf(angle * 1.7f + k * 1.3f)) * 14);
    cv.fillRect(94 + k * 8, 67 - h / 2, 5, h, a);
  }
  // play / pause badge on the left
  cv.fillCircle(19, 58, 11, a);
  if (paused) cv.fillTriangle(16, 52, 16, 64, 25, 58, BG);
  else { cv.fillRect(14, 53, 4, 11, BG); cv.fillRect(21, 53, 4, 11, BG); }
  // volume meter on the right
  int v = volLevel() * 60 / 15;
  cv.fillRoundRect(217, 28, 8, 60, 3, CARD);
  cv.fillRect(217, 88 - v, 8, v, CYAN_);
  text("vol", 212, 92, DIM);
  // progress and time
  cv.fillRoundRect(20, 103, 200, 5, 2, CARD);
  cv.fillRoundRect(20, 103, max(4, (int)(200 * progress)), 5, 2, a);
  cv.fillCircle(20 + (int)(200 * progress), 105, 4, WHITE);
  text(clockTime(sec), 20, 112, WHITE);
  String end = clockTime(total);
  text(end, 220 - end.length() * 6, 112, DIM);
  show();
}

void play(const Item& it) {
  musicStop();
  // same heap fight as musicPlay() -- boot/wake sync holding Wi-Fi up can starve the decoder
  // on this no-PSRAM board, so give playback the memory back the moment it's actually wanted
  if (syncing) { wifiOff(); syncing = false; }
  ensureSpeaker();
  M5Cardputer.Speaker.setVolume(volume);
  auto* src = new AudioFileSourceSD(it.path.c_str());
  auto* out = new Out();
  auto* mp3 = new AudioGeneratorMP3();
  Busy working;
  if (mp3->begin(src, out)) {
    uint32_t drawn = 0;
    bool quit = false, paused = false;
    float angle = 0;
    while (!quit && mp3->isRunning()) {
      for (auto& k : readKeys(false)) {
        drawn = 0;
        if (k.enter || k.esc || k.del) quit = true;
        if (k.c == ' ') paused = !paused;
        if (k.left || k.right) {   // 64 kbps = 8000 bytes per second
          long to = (long)src->getPos() + (k.right ? 40000 : -40000);
          src->seek(constrain(to, 0L, (long)src->getSize() - 1), SEEK_SET);
        }
        if (k.up) stepVolume(1);
        if (k.down) stepVolume(-1);
        M5Cardputer.Speaker.setVolume(volume);
      }
      if (quit) break;
      if (paused) delay(10);
      else if (!mp3->loop()) break;
      if (millis() - drawn > 120) {
        drawn = millis();
        if (!paused) angle += 0.45f;
        float p = src->getSize() ? (float)src->getPos() / src->getSize() : 0;
        drawTape(it.label, p, src->getPos() / 8000, src->getSize() / 8000, paused, angle);
      }
    }
    if (quit) M5Cardputer.Speaker.stop();   // silence right away
    mp3->stop();
    while (!quit && M5Cardputer.Speaker.isPlaying()) delay(5);
    M5Cardputer.Speaker.stop();
    prefs.putInt("vol", volume);
  } else toast("Can't play that file", UI_PINK);
  delete mp3; delete out; delete src;
}

// ---------- notepad ----------
void edit(const String& path) {
  String s;
  File f = SD.open(path);
  if (f) {
    if (f.size() > 8000) { f.close(); return toast("Note too big", UI_PINK); }
    s = f.readString();
    f.close();
  }
  int cur = s.length();
  bool dirty = false, unsaved = false, redraw = true;
  uint32_t saved = millis(), drawn = 0;
  // start index (in s) of each wrapped display line, for up/down cursor movement;
  // mirrors the wrapping rule used below when the lines are drawn
  auto wrapStarts = [&]() {
    std::vector<int> starts = {0};
    int lineStart = 0, lineLen = 0, lastSpace = -1;
    for (int i = 0; i < (int)s.length(); i++) {
      if (s[i] == '\n') {
        starts.push_back(i + 1);
        lineStart = i + 1; lineLen = 0; lastSpace = -1;
        continue;
      }
      if (lineLen >= 36) {
        if (lastSpace > lineStart) {
          int restStart = lastSpace + 1;
          starts.push_back(restStart);
          lineLen = i - restStart;
          lineStart = restStart;
        } else {
          starts.push_back(i);
          lineStart = i; lineLen = 0;
        }
        lastSpace = -1;
      }
      if (s[i] == ' ') lastSpace = i;
      lineLen++;
    }
    return starts;
  };
  auto save = [&]() {
    File o = SD.open(path, FILE_WRITE);
    if (!o) return false;
    bool ok = o.print(s) == s.length();
    o.close();
    if (ok) unsaved = false;
    saved = millis();
    return ok;
  };
  while (true) {
    if (unsaved && millis() - saved > (batLow ? 2000 : 10000)) save();
    if (millis() - drawn > 5000) redraw = true;
    for (auto& k : readKeys(true)) {
      redraw = true;
      if (k.esc) {
        if (!dirty) return;
        if (!save()) return toast("Save failed", UI_PINK);
        return toast("Note saved", LIME);
      }
      String add;
      if (k.enter) add = "\n";
      else if (k.tab) add = clockSet() ? stamp(h12 ? "%b %d %I:%M %p: " : "%b %d %H:%M: ") : String(" ");
      else if (k.c) add = String(k.c);
      if (add.length() && s.length() + add.length() <= 8000) {
        s = s.substring(0, cur) + add + s.substring(cur);
        cur += add.length();
        dirty = unsaved = true;
      }
      if (k.del && cur > 0) { s.remove(--cur, 1); dirty = unsaved = true; }
      if (k.left && cur > 0) cur--;
      if (k.right && cur < (int)s.length()) cur++;
      if (k.up || k.down) {
        std::vector<int> starts = wrapStarts();
        int line = 0;
        for (int j = 0; j < (int)starts.size(); j++) { if (starts[j] <= cur) line = j; else break; }
        int col = cur - starts[line];
        int newLine = constrain(line + (k.down ? 1 : -1), 0, (int)starts.size() - 1);
        int lineEnd = newLine + 1 < (int)starts.size() ? starts[newLine + 1] : (int)s.length();
        cur = min(starts[newLine] + col, lineEnd);
      }
    }
    if (redraw) {
      redraw = false;
      drawn = millis();
      std::vector<String> lines = {""};
      for (int i = 0; i <= (int)s.length(); i++) {
        if (i == cur) lines.back() += '\x01';   // cursor marker
        if (i == (int)s.length()) break;
        if (s[i] == '\n') { lines.push_back(""); continue; }
        if (lines.back().length() >= 36) {      // wrap at the last space
          int sp = lines.back().lastIndexOf(' ');
          String rest = sp > 0 ? lines.back().substring(sp + 1) : String("");
          if (sp > 0) lines.back().remove(sp);
          lines.push_back(rest);
        }
        lines.back() += s[i];
      }
      int at = 0;
      for (int i = 0; i < (int)lines.size(); i++)
        if (lines[i].indexOf('\x01') >= 0) { at = i; lines[i].replace('\x01', '_'); }
      frame("", UI_GOLD, "` save  Tab time  Fn+arrows move");
      int top = max(0, at - 8);
      for (int i = top; i < (int)lines.size() && i < top + 9; i++)
        text(lines[i], 10, 28 + (i - top) * 10, WHITE);
      show();
    }
    delay(10);
  }
}

// ---------- shared list ----------
void library(bool notes) {
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  const char* dir = notes ? "/notes" : "/rec";
  uint16_t accent = notes ? UI_GOLD : UI_PINK;
  int sel = 0;
  auto items = scan(dir, notes);
  bool redraw = true;
  uint32_t drawn = 0;
  while (true) {
    if (redraw || millis() - drawn > 5000) {
      redraw = false;
      drawn = millis();
      frame("", accent, "Enter open  R rename  Del  ` back");
      int total = items.size() + 1, top = max(0, sel - 4);
      for (int i = top; i < total && i < top + 5; i++) {
        int y = 27 + (i - top) * 19;
        bool on = i == sel;
        cv.fillRoundRect(8, y, 224, 17, 5, on ? accent : CARD);
        uint16_t col = on ? BG : WHITE;
        text(i == 0 ? String(notes ? "+ New note" : "+ New recording") : items[i - 1].label, 16, y + 5, col);
        if (i) text(items[i - 1].info, 226 - items[i - 1].info.length() * 6, y + 5, col);
      }
      show();
    }
    for (auto& k : readKeys(false)) {
      redraw = true;
      int total = items.size() + 1;
      if (k.esc) return;
      if (k.up) sel = (sel + total - 1) % total;
      if (k.down) sel = (sel + 1) % total;
      bool changed = false;
      if (k.c == 'r' && sel) {
        String old = items[sel - 1].path;
        int slash = old.lastIndexOf('/'), dot = old.lastIndexOf('.');
        String name = old.substring(slash + 1, dot);
        if (prompt("Rename", name, 24)) {
          name.trim();
          for (const char* b = "\\/:*?\"<>|&#%+"; *b; b++) name.replace(*b, '-');
          String to = old.substring(0, slash + 1) + name + old.substring(dot);
          if (!name.length()) toast("Name is empty", UI_PINK);
          else if (to != old && (SD.exists(to) || !SD.rename(old, to))) toast("Name already used", UI_PINK);
        }
        changed = true;
      }
      if (k.enter) {
        if (notes) {
          String p = sel ? items[sel - 1].path : nextName(dir, "note", "txt");
          if (p.length()) edit(p);
          changed = true;
        } else if (sel) play(items[sel - 1]);
        else { record(); changed = true; }
      }
      if (k.del && sel && confirmDelete()) { SD.remove(items[sel - 1].path); changed = true; }
      if (changed) {
        items = scan(dir, notes);
        sel = min(sel, (int)items.size());
        break;
      }
    }
    delay(10);
  }
}

// ---------- Wi-Fi, clock, transfer ----------
WebServer server(80);
String pin;

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}
// A normal WiFi.mode(WIFI_OFF) stops the radio but leaves the driver's internal RX/TX
// buffer pools allocated, which fragments the heap over repeated connect cycles -- on a
// chip with no PSRAM that eventually starves something else (like the recorder's encoder,
// which needs ~90KB in one contiguous block). esp_wifi_deinit() actually releases them, at
// the cost of a slower reconnect next time (the driver has to fully re-init from scratch,
// same as a cold boot would) -- so this is only worth it right before something that
// needs a big contiguous block, not for routine Wi-Fi use like a weather refresh or clock sync.
void wifiOffDeep() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  esp_wifi_deinit();
}
bool connectWifi() {
  if (!ssid.length()) { toast("Set Wi-Fi in Settings", UI_PINK); return false; }
  syncing = false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), wpass.c_str());
  frame("", CYAN_, "` cancel");
  text("Connecting...", 81, 62, WHITE);
  show();
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    for (auto& k : readKeys(false)) if (k.esc) start = millis() - 15000;
    delay(20);
  }
  if (WiFi.status() != WL_CONNECTED) {
    wifiOff();
    toast("Couldn't connect", UI_PINK);
    return false;
  }
  configTzTime(ZONES[zone], "pool.ntp.org");
  for (int i = 0; i < 50 && !clockSet(); i++) delay(100);
  return true;
}
int wifiBars(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -78) return 2;
  return 1;
}
// Scans for nearby Wi-Fi networks and lets you pick one instead of typing the name blind.
// Falls back to the old manual-entry prompt if the scan comes back empty, or if you ask for it.
void wifiPick() {
  struct Net { String ssid; int rssi; bool open; };
  std::vector<Net> nets;
  toast("Scanning for Wi-Fi...", UI_BLUE);
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool dup = false;
    for (auto& e : nets) if (e.ssid == s) { dup = true; if (WiFi.RSSI(i) > e.rssi) e.rssi = WiFi.RSSI(i); break; }
    if (!dup) nets.push_back({s, WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();   // free the scan results before anything else touches the heap
  // a full driver reset here, not just a radio-off -- scanning and then connecting shortly
  // after, without resetting in between, is what was making the real connect drag afterward
  wifiOffDeep();
  std::sort(nets.begin(), nets.end(), [](const Net& a, const Net& b) { return a.rssi > b.rssi; });
  if (nets.empty()) { prompt("Wi-Fi name", ssid, 32); return; }
  int sel = 0;
  bool redraw = true;
  while (true) {
    if (redraw) {
      redraw = false;
      frame("Pick a network", UI_BLUE, "Enter select  m manual  ` cancel");
      int rows = 5, rowH = 18;
      int top = max(0, min(sel - rows / 2, (int)nets.size() - rows));
      for (int i = top; i < (int)nets.size() && i < top + rows; i++) {
        int y = 24 + (i - top) * rowH;
        bool on = i == sel;
        if (on) cv.fillRoundRect(8, y, 224, 16, 5, UI_BLUE);
        text(nets[i].ssid.substring(0, 19), 14, y + 4, on ? BG : WHITE);
        int bars = wifiBars(nets[i].rssi);
        for (int b = 0; b < 4; b++)
          if (b < bars) cv.fillRect(186 + b * 6, y + 14 - (3 + b * 3), 4, 3 + b * 3, on ? BG : UI_MINT);
        if (!nets[i].open) {
          cv.drawRoundRect(214, y + 2, 5, 4, 2, on ? BG : UI_GOLD);
          cv.fillRoundRect(213, y + 5, 7, 6, 1, on ? BG : UI_GOLD);
        }
      }
      show();
    }
    for (auto& k : readKeys(false)) {
      redraw = true;
      if (k.esc) return;
      if (k.up) sel = (sel + (int)nets.size() - 1) % (int)nets.size();
      if (k.down) sel = (sel + 1) % (int)nets.size();
      if (k.c == 'm') { prompt("Wi-Fi name", ssid, 32); return; }
      if (k.enter) { ssid = nets[sel].ssid; return; }
    }
    delay(10);
  }
}
bool allowed() {
  if (server.authenticate("bree", pin.c_str())) return true;
  server.requestAuthentication();
  return false;
}
// defined in the music section
String lower(String v);
bool isAudio(const String& n);
String baseName(const String& p);
void readDir(const String& dir, std::vector<String>& dirs, std::vector<String>& files);

bool isImage(const String& n) {
  String l = lower(n);
  return l.endsWith(".jpg") || l.endsWith(".jpeg") || l.endsWith(".png") || l.endsWith(".bmp") || l.endsWith(".gif");
}
void listDir(const String& dir, std::vector<String>& dirs, std::vector<String>& files) {
  File d = SD.open(dir);
  if (!d) return;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    if (!n.startsWith(".")) (f.isDirectory() ? dirs : files).push_back((dir == "/" ? String("") : dir) + "/" + n);
    f.close();
  }
  auto byName = [](const String& a, const String& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; };
  std::sort(dirs.begin(), dirs.end(), byName);
  std::sort(files.begin(), files.end(), byName);
}

String tok;                 // stops other websites from sending commands to the device
File upFile;
String upPath;
bool upOk = false;
int upFailed = 0;

bool safePath(const String& p, const char* root) {
  return (p == root || p.startsWith(String(root) + "/")) && p.indexOf("..") < 0;
}
String cleanName(String n) {
  n = n.substring(n.lastIndexOf('/') + 1);
  n = n.substring(n.lastIndexOf('\\') + 1);
  for (const char* bad = ":*?\"<>|"; *bad; bad++) n.replace(*bad, '-');
  n.trim();
  while (n.startsWith(".")) n.remove(0, 1);
  return n;
}
// The web app. Everything it shows comes from the /api routes below.
const char WEB_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>BreeOS</title>
<link rel="icon" href="data:,">
<style>
:root{--bg:#0f0f1f;--card:#1b1b32;--card2:#242442;--line:#33335a;--text:#fff;--dim:#9b9bc0;--pink:#ff5c96;--cyan:#40d4f4;--gold:#ffc83c;--lime:#8ce664;--purple:#aa82ff;--c:var(--purple)}
*{box-sizing:border-box;margin:0;padding:0}
body{background:var(--bg);color:var(--text);font:15px/1.4 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;padding-bottom:120px}
.wrap{max-width:860px;margin:0 auto;padding:16px}
header{display:flex;align-items:center;gap:14px;margin-bottom:16px}
header svg{flex:none}
h1{font-size:24px;letter-spacing:.3px}
.store{margin-left:auto;text-align:right;color:var(--dim);font-size:13px;min-width:150px}
.bar{height:8px;background:var(--card2);border-radius:9px;overflow:hidden;margin-top:5px}
.bar i{display:block;height:100%;width:0;background:var(--c);border-radius:9px;transition:width .2s}
nav{display:flex;gap:8px;overflow-x:auto;padding-bottom:6px;margin-bottom:12px}
button,select,input,textarea{font:inherit;color:inherit;border:1px solid var(--line);background:var(--card);border-radius:12px}
button{padding:9px 14px;cursor:pointer;white-space:nowrap}
button:hover{border-color:var(--c)}
button:focus-visible,input:focus-visible,select:focus-visible,textarea:focus-visible{outline:2px solid var(--c);outline-offset:1px}
nav button.on,button.main{background:var(--c);border-color:var(--c);color:#12121f;font-weight:700}
button.danger{color:var(--pink)}
.tools{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:10px}
.tools input{flex:1;min-width:140px;padding:9px 12px}
select{padding:9px}
.crumbs{display:flex;flex-wrap:wrap;align-items:center;gap:4px;margin-bottom:10px;color:var(--dim)}
.crumbs button{background:none;border:0;padding:3px 6px;color:var(--c)}
.crumbs label{margin-left:auto;display:flex;gap:6px;align-items:center;cursor:pointer}
#list{display:flex;flex-direction:column;gap:6px}
.row{display:flex;align-items:center;gap:10px;background:var(--card);border:1px solid transparent;border-radius:14px;padding:8px 10px}
.row.sel{border-color:var(--c);background:var(--card2)}
input[type=checkbox]{width:18px;height:18px;accent-color:var(--c);flex:none}
.ic{width:44px;height:44px;flex:none;border-radius:10px;background:var(--card2);display:flex;align-items:center;justify-content:center;font-size:20px;color:var(--c);overflow:hidden;cursor:pointer}
.ic img{width:100%;height:100%;object-fit:cover}
.name{flex:1;min-width:0;cursor:pointer}
.name b{display:block;font-weight:600;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.name span{font-size:12px;color:var(--dim)}
.row button{padding:6px 11px;background:none}
.empty{text-align:center;color:var(--dim);padding:44px 10px;border:2px dashed var(--line);border-radius:18px}
#drop{position:fixed;inset:10px;border:3px dashed var(--c);border-radius:22px;background:#0f0f1fe6;display:none;align-items:center;justify-content:center;font-size:22px;z-index:30;pointer-events:none}
.dock{position:fixed;left:0;right:0;bottom:0;display:flex;flex-direction:column;align-items:center;gap:8px;padding:10px;z-index:10;pointer-events:none}
.panel{width:100%;max-width:828px;background:var(--card2);border:1px solid var(--line);border-radius:16px;padding:10px 12px;pointer-events:auto;box-shadow:0 8px 30px #0008;display:none}
.panel.on{display:block}
.line{display:flex;align-items:center;gap:8px;flex-wrap:wrap}
.line .grow{flex:1;min-width:0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
audio{width:100%;height:36px;margin-top:8px}
dialog{margin:auto;width:min(560px,94vw);background:var(--card);color:var(--text);border:1px solid var(--c);border-radius:18px;padding:18px}
dialog::backdrop{background:#000b}
dialog h2{font-size:18px;margin-bottom:12px;overflow-wrap:anywhere}
dialog input[type=text],dialog select,dialog textarea{width:100%;padding:10px 12px;background:var(--bg)}
dialog textarea{height:45vh;resize:vertical}
dialog img{display:block;max-width:100%;max-height:65vh;margin:0 auto;border-radius:12px}
dialog .line{justify-content:flex-end;margin-top:14px}
.hint{color:var(--dim);font-size:13px;margin-top:6px}
#toast{position:fixed;top:14px;left:50%;transform:translateX(-50%);background:var(--gold);color:#12121f;font-weight:600;padding:9px 18px;border-radius:12px;display:none;z-index:40;max-width:92vw}
#toast.bad{background:var(--pink)}
@media(max-width:520px){.store{min-width:110px}.row{gap:8px}.row .dl{display:none}h1{font-size:20px}.tools input{flex-basis:100%}}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <svg width="46" height="50" viewBox="0 0 46 50" aria-hidden="true">
      <path d="M22 12V4h3v8z" fill="#8ce664"/><ellipse cx="31" cy="6" rx="8" ry="4" fill="#8ce664"/>
      <circle cx="23" cy="30" r="19" fill="#96ebaa"/>
      <circle cx="16" cy="27" r="3" fill="#0f0f1f"/><circle cx="30" cy="27" r="3" fill="#0f0f1f"/>
      <circle cx="11" cy="34" r="3" fill="#ff5c96"/><circle cx="35" cy="34" r="3" fill="#ff5c96"/>
      <path d="M19 35q4 5 8 0" stroke="#0f0f1f" stroke-width="2.5" fill="none" stroke-linecap="round"/>
    </svg>
    <div><h1>BreeOS</h1><div class="hint" style="margin:0">File transfer</div></div>
    <div class="store"><span id="space"></span><div class="bar"><i id="used"></i></div></div>
  </header>
  <nav id="tabs"></nav>
  <div class="tools">
    <input id="find" type="search" placeholder="Search this folder" aria-label="Search this folder">
    <select id="sort" aria-label="Sort by">
      <option value="name">Name</option><option value="new">Newest</option><option value="big">Largest</option>
    </select>
    <button id="newdir">New folder</button>
    <button id="newnote">New note</button>
    <button id="add" class="main">Upload</button>
    <input id="pick" type="file" multiple hidden>
  </div>
  <div class="crumbs" id="crumbs"></div>
  <div id="list"></div>
</div>
<div id="drop">Drop to upload</div>
<div class="dock">
  <div class="panel" id="queue">
    <div class="line"><span class="grow" id="qname"></span><span id="qcount"></span><button id="qstop">Cancel</button></div>
    <div class="bar"><i id="qbar"></i></div>
  </div>
  <div class="panel" id="picked">
    <div class="line"><span class="grow" id="pickn"></span>
      <button id="bget">Download</button><button id="bmove">Move</button><button id="bdel" class="danger">Delete</button><button id="bnone">Clear</button>
    </div>
  </div>
  <div class="panel" id="player">
    <div class="line"><span class="grow" id="song"></span><button id="prev">Prev</button><button id="next">Next</button><button id="shut">Close</button></div>
    <audio id="audio" controls></audio>
  </div>
</div>
<dialog id="dlg"></dialog>
<div id="toast" role="status"></div>
<script>
const TABS=[
  {p:'/music',n:'Music',c:'#aa82ff',ext:/\.(mp3|wav|flac|aac)$/i,dirs:true,up:true},
  {p:'/images',n:'Photos',c:'#78e6c8',ext:/\.(jpe?g|png|bmp|gif)$/i,dirs:true,up:true},
  {p:'/rec',n:'Recordings',c:'#ff5c96'},
  {p:'/notes',n:'Notes',c:'#ffc83c'},
  {p:'/screenshots',n:'Screenshots',c:'#40d4f4'}];
const AUDIO=/\.(mp3|wav|flac|aac)$/i,PIC=/\.(jpe?g|png|bmp|gif)$/i,TXT=/\.txt$/i;
const $=id=>document.getElementById(id);
let tab=TABS[0],dir='/music',items=[],token='',sel=new Set(),seq=0;

function el(tag,props,...kids){const e=document.createElement(tag);Object.assign(e,props||{});e.append(...kids);return e}
function size(b){if(b<1024)return b+' B';const u=['KB','MB','GB','TB'];let i=-1;do{b/=1024;i++}while(b>=1024&&i<3);return b.toFixed(b<10?1:0)+' '+u[i]}
const full=it=>dir+'/'+it.n;
const fileUrl=(p,inline)=>'/get?f='+encodeURIComponent(p)+(inline?'&inline=1':'');
let toastTimer;
function toast(msg,bad){const t=$('toast');t.textContent=msg;t.className=bad?'bad':'';t.style.display='block';clearTimeout(toastTimer);toastTimer=setTimeout(()=>t.style.display='none',3200)}
const LOST='Lost the connection. Is Transfer still open on the Cardputer?';

// The Cardputer answers one request at a time, so requests wait in line
let line=Promise.resolve();
function queued(job){const r=line.then(job);line=r.catch(()=>{});return r}
function get(url,type){return queued(async()=>{const r=await fetch(url,{cache:'no-store'});if(!r.ok)throw new Error(r.status);return type==='json'?r.json():type==='text'?r.text():r.blob()})}
function send(path,args){return queued(async()=>{
  const r=await fetch(path,{method:'POST',body:new URLSearchParams({t:token,...args})});
  if(!r.ok)throw new Error(await r.text()||r.status)})}

async function load(){
  const mine=++seq;
  try{
    const d=await get('/api/list?d='+encodeURIComponent(dir),'json');
    if(mine!==seq)return;
    token=d.t;items=d.items;
    if(dir===songDir){ // drop songs that were deleted, moved or renamed from the play queue
      const now=songs[at],gone=songs.slice(0,at+1).filter(n=>!items.some(i=>i.n===n)).length;
      songs=songs.filter(n=>items.some(i=>i.n===n));at=songs.includes(now)?songs.indexOf(now):at-gone}
    sel=new Set([...sel].filter(n=>items.some(i=>i.n===n)));
    $('space').textContent=size(d.free)+' free of '+size(d.total);
    $('used').style.width=(d.total?100*(d.total-d.free)/d.total:0)+'%';
    draw();
  }catch(e){if(mine===seq){toast(LOST,true);$('list').replaceChildren(el('div',{className:'empty'},LOST))}}
}
function open(path){dir=path;sel.clear();items=[];$('find').value='';$('list').replaceChildren(el('div',{className:'empty'},'Loading...'));chrome();load()}

function chrome(){
  document.documentElement.style.setProperty('--c',tab.c);
  $('tabs').replaceChildren(...TABS.map(t=>el('button',{textContent:t.n,className:t===tab?'on':'',onclick:()=>{tab=t;thumbs.length=0;open(t.p)}})));
  $('newdir').hidden=!tab.dirs;$('add').hidden=!tab.up;$('newnote').hidden=tab.p!=='/notes';
}
function shown(){
  const q=$('find').value.toLowerCase(),by=$('sort').value;
  return items.filter(i=>i.n.toLowerCase().includes(q)).sort((a,b)=>(b.d-a.d)||(by==='new'?b.m-a.m:by==='big'?b.s-a.s:0)||a.n.localeCompare(b.n,undefined,{numeric:true}));
}
function draw(){
  const parts=dir.slice(1).split('/'),c=$('crumbs');
  c.replaceChildren();
  parts.forEach((p,i)=>{const to='/'+parts.slice(0,i+1).join('/');if(i)c.append('/');
    c.append(el('button',{textContent:i?p:tab.n,onclick:()=>open(to)}))});
  const list=shown();
  const all=el('input',{type:'checkbox',checked:list.length>0&&list.every(i=>sel.has(i.n))});
  all.onchange=()=>{list.forEach(i=>all.checked?sel.add(i.n):sel.delete(i.n));draw()};
  if(list.length)c.append(el('label',{},all,'Select all'));
  $('list').replaceChildren(...list.map(row));
  if(!list.length)$('list').append(el('div',{className:'empty'},$('find').value?'Nothing matches':tab.up?'Nothing here yet. Drop files anywhere on this page, or press Upload.':'Nothing here yet'));
  picked();
}
function row(it){
  const box=el('input',{type:'checkbox',checked:sel.has(it.n)});
  const r=el('div',{className:'row'+(sel.has(it.n)?' sel':'')});
  box.setAttribute('aria-label','Select '+it.n);
  box.onchange=()=>{box.checked?sel.add(it.n):sel.delete(it.n);r.classList.toggle('sel',box.checked);picked()};
  const act=()=>it.d?open(full(it)):AUDIO.test(it.n)?play(it.n):PIC.test(it.n)?view(it):TXT.test(it.n)?note(full(it)):save(full(it));
  const icon=el('div',{className:'ic',onclick:act},it.d?'\u{1F4C1}':AUDIO.test(it.n)?'\u266B':PIC.test(it.n)?'\u25A3':'\u2261');
  if(!it.d&&PIC.test(it.n)&&it.s<400000)thumb(icon,full(it));
  const when=it.m>1700000000?new Date(it.m*1000).toLocaleDateString(undefined,{month:'short',day:'numeric',year:'numeric'}):'';
  r.append(box,icon,el('div',{className:'name',onclick:act},el('b',{textContent:it.n}),el('span',{textContent:[it.d?'Folder':size(it.s),when].filter(Boolean).join('  \u00B7  ')})));
  if(!it.d)r.append(el('button',{className:'dl',textContent:'Download',onclick:()=>save(full(it))}));
  const more=el('button',{textContent:'\u22EF',onclick:()=>menu(it)});
  more.setAttribute('aria-label','More for '+it.n);
  r.append(more);
  return r;
}
// small pictures load one by one, after anything you ask for
const thumbs=[],cache=new Map();let thumbing=false;
function thumb(box,path){
  if(cache.has(path))return box.replaceChildren(el('img',{src:cache.get(path),alt:''}));
  thumbs.push([box,path]);pump();
}
async function pump(){
  if(thumbing)return;thumbing=true;
  while(thumbs.length){
    const[box,path]=thumbs.shift();
    if(!box.isConnected&&cache.has(path))continue;
    try{
      if(!cache.has(path)){await new Promise(r=>setTimeout(r,30));if(!box.isConnected)continue;cache.set(path,URL.createObjectURL(await get(fileUrl(path,true))))}
      box.replaceChildren(el('img',{src:cache.get(path),alt:''}));
    }catch(e){}
  }
  thumbing=false;
}

function save(path){const a=el('a',{href:fileUrl(path),download:path.split('/').pop()});document.body.append(a);a.click();a.remove()}
function picked(){
  $('picked').classList.toggle('on',sel.size>0);
  $('pickn').textContent=sel.size+' selected';
  $('bget').hidden=!items.some(i=>sel.has(i.n)&&!i.d);
  $('bmove').hidden=!tab.dirs;
}

// ---------- dialogs ----------
function dialog(title,body,buttons){
  const d=$('dlg');
  if(d.open)d.close();
  d.replaceChildren(el('h2',{textContent:title}),...body,el('div',{className:'line'},...buttons));
  d.showModal();
}
const shutDialog=()=>$('dlg').close();
const btn=(text,fn,cls)=>el('button',{textContent:text,onclick:fn,className:cls||''});
function ask(title,value,ok,done){
  const input=el('input',{type:'text',value,maxLength:80});
  const go=()=>{const v=input.value.trim();if(!v)return;shutDialog();done(v)};
  input.onkeydown=e=>{if(e.key==='Enter'){e.preventDefault();go()}};
  dialog(title,[input],[btn('Cancel',shutDialog),btn(ok,go,'main')]);
  input.focus();const dot=value.lastIndexOf('.');input.setSelectionRange(0,dot>0?dot:value.length);
}
async function change(job,done){
  try{await job();if(done)toast(done)}catch(e){toast(e.message==='Failed to fetch'?LOST:'Couldn\u2019t do that: '+e.message,true)}
  cache.clear();load();
}
function menu(it){
  const b=[btn('Close',shutDialog),btn('Delete',()=>remove([it]),'danger')];
  if(tab.dirs)b.push(btn('Move',()=>moveTo([it])));
  b.push(btn('Rename',()=>ask('Rename',it.n,'Rename',name=>{
    const dot=it.n.lastIndexOf('.');
    if(!it.d&&dot>0&&!name.toLowerCase().endsWith(it.n.slice(dot).toLowerCase()))name+=it.n.slice(dot);
    change(()=>send('/api/move',{p:full(it),to:dir+'/'+name}),'Renamed')})));
  if(!it.d)b.push(btn('Download',()=>{shutDialog();save(full(it))},'main'));
  dialog(it.n,[],b);
}
function remove(list){
  const folders=list.some(i=>i.d);
  dialog(list.length===1?'Delete '+list[0].n+'?':'Delete '+list.length+' items?',
    [el('div',{className:'hint',textContent:(folders?'Folders are deleted with everything inside. ':'')+'This can\u2019t be undone.'})],
    [btn('Cancel',shutDialog),btn('Delete',()=>{shutDialog();const at=dir;
      change(async()=>{for(const i of list){await send('/api/delete',{p:at+'/'+i.n});sel.delete(i.n)}},'Deleted')},'main')]);
}
async function moveTo(list){
  let dirs;
  try{dirs=(await get('/api/dirs?d='+encodeURIComponent(tab.p),'json'))}catch(e){return toast(LOST,true)}
  const at=dir,options=[tab.p,...dirs].filter(p=>p!==at&&!list.some(i=>i.d&&(p===at+'/'+i.n||p.startsWith(at+'/'+i.n+'/'))));
  if(!options.length)return toast('Make a folder first',true);
  const pick=el('select',{},...options.map(p=>el('option',{value:p,textContent:tab.n+p.slice(tab.p.length)})));
  dialog('Move to',[pick],[btn('Cancel',shutDialog),btn('Move',()=>{shutDialog();
    change(async()=>{for(const i of list){await send('/api/move',{p:at+'/'+i.n,to:pick.value+'/'+i.n});sel.delete(i.n)}},'Moved')},'main')]);
}
async function view(it){
  const pics=shown().filter(i=>!i.d&&PIC.test(i.n));
  const at=pics.findIndex(i=>i.n===it.n),path=full(it);
  const box=el('div',{className:'hint',textContent:'Loading...'});
  const step=d=>view(pics[(at+d+pics.length)%pics.length]);
  dialog(it.n,[box],[btn('Prev',()=>step(-1)),btn('Next',()=>step(1)),btn('Download',()=>save(path)),btn('Close',shutDialog,'main')]);
  try{
    if(!cache.has(path))cache.set(path,URL.createObjectURL(await get(fileUrl(path,true))));
    box.replaceWith(el('img',{src:cache.get(path),alt:it.n}));
  }catch(e){box.textContent=LOST}
}
async function note(path){
  let text='';
  if(path){try{text=await get(fileUrl(path,true),'text')}catch(e){return toast(LOST,true)}}
  const d=new Date(),two=n=>String(n).padStart(2,'0');
  const name=el('input',{type:'text',maxLength:60,value:'note_'+String(d.getFullYear()).slice(2)+two(d.getMonth()+1)+two(d.getDate())+'_'+two(d.getHours())+two(d.getMinutes())+two(d.getSeconds())});
  name.setAttribute('aria-label','Note name');
  const area=el('textarea',{value:text});
  area.setAttribute('aria-label','Note text');
  const count=el('div',{className:'hint'});
  const ok=btn('Save',async()=>{
    const p=path||'/notes/'+name.value.trim().replace(/\.txt$/i,'')+'.txt';
    ok.disabled=true;
    try{await send('/api/save',{p,text:area.value,new:path?'':'1'});shutDialog();toast('Note saved');load()}
    catch(e){ok.disabled=false;toast('Couldn\u2019t save: '+e.message,true)}
  },'main');
  area.oninput=()=>{const n=new TextEncoder().encode(area.value).length;count.textContent=n+' / 8000';ok.disabled=n>8000};
  dialog(path?path.split('/').pop():'New note',path?[area,count]:[name,area,count],[btn('Cancel',()=>{if(area.value.replace(/\r/g,'')===text.replace(/\r/g,'')||confirm('Discard your changes?'))shutDialog()}),ok]);
  area.oninput();area.focus();
}
$('dlg').addEventListener('cancel',e=>{if($('dlg').querySelector('textarea'))e.preventDefault()});

// ---------- player ----------
let songs=[],songDir='',at=0,songUrl='',songSeq=0;
function play(name){songDir=dir;songs=shown().filter(i=>!i.d&&AUDIO.test(i.n)).map(i=>i.n);start(songs.indexOf(name))}
async function start(i){
  if(!songs.length)return;
  at=(i+songs.length)%songs.length;
  const mine=++songSeq,a=$('audio');
  a.pause();$('player').classList.add('on');$('song').textContent='Loading '+songs[at]+'...';
  try{
    // the whole file is fetched first, so the Cardputer is free again and seeking works
    const blob=await get(fileUrl(songDir+'/'+songs[at],true));
    if(mine!==songSeq)return;
    URL.revokeObjectURL(songUrl);songUrl=URL.createObjectURL(blob);
    a.src=songUrl;$('song').textContent=songs[at];a.play().catch(()=>{});
  }catch(e){if(mine===songSeq)$('song').textContent=LOST}
}
$('prev').onclick=()=>start(at-1);
$('next').onclick=()=>start(at+1);
$('audio').onended=()=>{if(at+1<songs.length)start(at+1)};
$('shut').onclick=()=>{songSeq++;$('audio').pause();$('audio').removeAttribute('src');$('player').classList.remove('on')};

// ---------- upload ----------
let waiting=[],xhr=null,total=0,done=0,failed=[];
function upload(files){
  if(!tab.up)return toast('Uploads go in Music or Photos',true);
  const good=[...files].filter(f=>tab.ext.test(f.name)&&!f.name.startsWith('.'));
  if(good.length<files.length)toast((files.length-good.length)+' skipped: '+tab.n+' can\u2019t use that type',true);
  if(!good.length)return;
  waiting.push(...good.map(f=>({f,to:dir})));total+=good.length;
  if(total===good.length)nextUp();else qtext();
}
function qtext(){$('qcount').textContent=(done+1)+' of '+total}
function nextUp(){
  const job=waiting.shift();
  if(!job){
    $('queue').classList.remove('on');
    if(failed.length)toast('Not saved: '+failed.join(', '),true);else if(done)toast('Uploaded '+done+(done===1?' file':' files'));
    total=done=0;failed=[];load();return;
  }
  $('queue').classList.add('on');$('qname').textContent=job.f.name;qtext();$('qbar').style.width='0';
  queued(()=>new Promise(res=>{
    const body=new FormData();body.append('f',job.f,job.f.name);
    xhr=new XMLHttpRequest();
    xhr.open('POST','/upload?t='+token+'&d='+encodeURIComponent(job.to));
    xhr.upload.onprogress=e=>{if(e.lengthComputable)$('qbar').style.width=(100*e.loaded/e.total)+'%'};
    xhr.onloadend=()=>{if(xhr.status===200)done++;else{failed.push(job.f.name+(xhr.status===409?' (already there or card full)':''));}xhr=null;res()};
    xhr.send(body);
  })).then(nextUp);
}
$('qstop').onclick=()=>{waiting=[];if(xhr)xhr.abort()};
window.onbeforeunload=e=>{if(xhr){e.preventDefault();e.returnValue=''}};

$('add').onclick=()=>$('pick').click();
$('pick').onchange=e=>{upload(e.target.files);e.target.value=''};
let depth=0;
const hasFiles=e=>e.dataTransfer&&[...e.dataTransfer.types].includes('Files');
addEventListener('dragenter',e=>{if(hasFiles(e)&&tab.up){depth++;$('drop').style.display='flex'}});
addEventListener('dragleave',e=>{if(hasFiles(e)&&tab.up&&--depth<=0){depth=0;$('drop').style.display='none'}});
addEventListener('dragover',e=>{if(hasFiles(e))e.preventDefault()});
addEventListener('drop',e=>{if(!hasFiles(e))return;e.preventDefault();depth=0;$('drop').style.display='none';upload(e.dataTransfer.files)});

$('find').oninput=draw;
$('sort').onchange=draw;
// keep the last rows clear of the panels at the bottom
new ResizeObserver(()=>document.body.style.paddingBottom=(document.querySelector('.dock').offsetHeight+30)+'px').observe(document.querySelector('.dock'));
$('newdir').onclick=()=>ask('New folder','','Create',n=>{const d=dir;change(()=>send('/api/mkdir',{d,n}),'Folder created')});
$('newnote').onclick=()=>note('');
$('bnone').onclick=()=>{sel.clear();draw()};
$('bdel').onclick=()=>remove(items.filter(i=>sel.has(i.n)));
$('bmove').onclick=()=>moveTo(items.filter(i=>sel.has(i.n)));
$('bget').onclick=async()=>{for(const i of items.filter(i=>sel.has(i.n)&&!i.d)){save(full(i));await new Promise(r=>setTimeout(r,900))}};
open(dir);
</script>
</body>
</html>
)HTML";

// defined further down
bool removeTree(const String& p, int depth = 0);
void readCard();
extern uint64_t cardTotal, cardFree;
extern bool cardStale;

const char* const ROOTS[] = {"/rec", "/notes", "/screenshots", "/music", "/images"};
// a tidy path inside one of the five folders: no "..", hidden names or odd slashes
bool webPath(const String& p, bool rootToo) {
  if (p.indexOf("//") >= 0 || p.indexOf("/.") >= 0 || p.indexOf('\\') >= 0 || p.endsWith("/")) return false;
  for (const char* root : ROOTS)
    if (safePath(p, root)) return rootToo || p != root;
  return false;
}
String rootOf(const String& p) {
  int i = p.indexOf('/', 1);
  return i < 0 ? p : p.substring(0, i);
}
String parentOf(const String& p) { return p.substring(0, p.lastIndexOf('/')); }
// which files may be put where
bool typeFits(const String& path) {
  String root = rootOf(path), l = lower(path);
  if (root == "/music") return isAudio(l);
  if (root == "/images" || root == "/screenshots") return isImage(l);
  if (root == "/rec") return l.endsWith(".mp3");
  return l.endsWith(".txt");
}
bool isFolder(const String& p) {
  File f = SD.open(p);
  bool d = f && f.isDirectory();
  f.close();
  return d;
}
String jsonText(const String& v) {
  String out = "\"";
  for (int i = 0; i < (int)v.length(); i++) {
    uint8_t c = v[i];
    if (c == '"' || c == '\\') out += '\\';
    if (c < 32) out += ' ';
    else out += (char)c;
  }
  return out + "\"";
}
void page() {
  if (!allowed()) return;
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html; charset=utf-8", WEB_PAGE);
}
void apiList() {
  if (!allowed()) return;
  String dir = server.arg("d");
  if (!webPath(dir, true)) return server.send(403);
  readCard();   // only measures again after a change
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);   // sent in pieces, to save memory
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", "");
  String out = "{\"t\":" + jsonText(tok) + ",\"total\":" + String((unsigned long long)cardTotal) +
               ",\"free\":" + String((unsigned long long)cardFree) + ",\"items\":[";
  File d = SD.open(dir);
  bool first = true;
  if (d) for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    if (!n.startsWith(".") && !n.endsWith(".part")) {
      out += String(first ? "" : ",") + "{\"n\":" + jsonText(n) + ",\"d\":" + (f.isDirectory() ? "true" : "false") +
             ",\"s\":" + String((unsigned long)f.size()) + ",\"m\":" + String((unsigned long)f.getLastWrite()) + "}";
      first = false;
      if (out.length() > 1400) { server.sendContent(out); out = ""; }
    }
    f.close();
  }
  server.sendContent(out + "]}");
  server.sendContent("");
}
void folderList(const String& dir, String& out, int depth, int& count) {
  std::vector<String> dirs, files;
  listDir(dir, dirs, files);
  for (auto& x : dirs) {
    if (count >= 200) return;
    out += String(count++ ? "," : "") + jsonText(x);
    if (depth < 4) folderList(x, out, depth + 1, count);
  }
}
void apiDirs() {
  if (!allowed()) return;
  String dir = server.arg("d");
  if (!webPath(dir, true)) return server.send(403);
  String out = "[";
  int count = 0;
  folderList(dir, out, 0, count);
  server.send(200, "application/json", out + "]");
}
void download() {
  if (!allowed()) return;
  String path = server.arg("f");
  if (!webPath(path, false)) return server.send(403);
  File f = SD.open(path);
  if (!f || f.isDirectory()) return server.send(404);
  // only sound, pictures and plain text are ever shown in the browser
  String l = lower(path), type = "application/octet-stream";
  if (server.hasArg("inline")) {
    if (l.endsWith(".mp3")) type = "audio/mpeg";
    else if (l.endsWith(".wav")) type = "audio/wav";
    else if (l.endsWith(".flac")) type = "audio/flac";
    else if (l.endsWith(".aac")) type = "audio/aac";
    else if (l.endsWith(".jpg") || l.endsWith(".jpeg")) type = "image/jpeg";
    else if (l.endsWith(".png")) type = "image/png";
    else if (l.endsWith(".gif")) type = "image/gif";
    else if (l.endsWith(".bmp")) type = "image/bmp";
    else if (l.endsWith(".txt")) type = "text/plain; charset=utf-8";
  } else server.sendHeader("Content-Disposition", "attachment; filename=\"" + baseName(path) + "\"");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.streamFile(f, type);
  f.close();
}
// every change needs the password and the page's own token
bool mayChange() {
  if (!allowed()) return false;
  if (server.arg("t") != tok) { server.send(403, "text/plain", "reload the page"); return false; }
  return true;
}
void reply(bool ok, const char* why) {
  cardStale = true;
  if (ok) server.send(200, "text/plain", "ok");
  else server.send(409, "text/plain", why);
}
void apiDelete() {
  if (!mayChange()) return;
  String p = server.arg("p");
  if (!webPath(p, false)) return server.send(403);
  reply(removeTree(p, 0), "couldn't delete it");
}
void apiMove() {             // rename and move
  if (!mayChange()) return;
  String from = server.arg("p"), to = server.arg("to");
  String name = baseName(to);
  if (!webPath(from, false) || !webPath(to, false) || rootOf(from) != rootOf(to)) return server.send(403);
  if (name != cleanName(name)) return reply(false, "that name has characters the card can't use");
  if (!SD.exists(from) || !isFolder(parentOf(to))) return reply(false, "it isn't there any more");
  if (!isFolder(from) && !typeFits(to)) return reply(false, "that file type doesn't belong there");
  if (to.startsWith(from + "/")) return reply(false, "a folder can't go inside itself");
  // FAT ignores capitals, so a change of capitals only is not a clash
  if (SD.exists(to) && !to.equalsIgnoreCase(from)) return reply(false, "that name is taken");
  reply(SD.rename(from, to), "the card refused");
}
void makeFolder() {
  if (!mayChange()) return;
  String d = server.arg("d"), n = cleanName(server.arg("n"));
  if (!webPath(d, true) || (rootOf(d) != "/music" && rootOf(d) != "/images")) return server.send(403);
  if (!n.length() || SD.exists(d + "/" + n)) return reply(false, "that name is taken or empty");
  reply(SD.mkdir(d + "/" + n), "the card refused");
}
void apiSave() {             // write a note
  if (!mayChange()) return;
  String p = server.arg("p"), body = server.arg("text");
  if (!webPath(p, false) || rootOf(p) != "/notes" || !typeFits(p)) return server.send(403);
  if (baseName(p) != cleanName(baseName(p))) return reply(false, "that name has characters the card can't use");
  body.replace("\r\n", "\n");
  if (body.length() > 8000) return reply(false, "notes can be up to 8000 characters");
  if (server.arg("new") == "1" && SD.exists(p)) return reply(false, "that name is taken");
  // write beside it first, so a full card can't destroy the old note
  File f = SD.open(p + ".part", FILE_WRITE);
  bool ok = f && f.print(body) == body.length();
  f.close();
  if (ok) {
    SD.remove(p);
    ok = SD.rename(p + ".part", p);
  } else SD.remove(p + ".part");
  reply(ok, "the card may be full");
}
void uploadStatus(const String& msg) {
  auto& s = M5Cardputer.Display;
  s.fillRect(8, 105, 133, 10, BG);
  s.setTextSize(1);
  s.setTextColor(CYAN_);
  s.setCursor(10, 106);
  s.print(msg.substring(0, 21));
}
void uploadData() {          // called repeatedly while a file arrives
  HTTPUpload& up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    upOk = false;
    String d = server.arg("d"), n = cleanName(up.filename);
    if (server.authenticate("bree", pin.c_str()) && server.arg("t") == tok && webPath(d, true) &&
        ((rootOf(d) == "/music" && isAudio(n)) || (rootOf(d) == "/images" && isImage(n))) && isFolder(d)) {
      upPath = d + "/" + n;
      if (!SD.exists(upPath)) {   // never overwrite
        upFile = SD.open(upPath + ".part", FILE_WRITE);
        upOk = (bool)upFile;
      }
    }
    if (upOk) uploadStatus("Receiving " + n);
    else upFailed++;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (upOk && upFile.write(up.buf, up.currentSize) != up.currentSize) {
      upOk = false;
      upFailed++;
      upFile.close();
      SD.remove(upPath + ".part");
    }
  } else if (upOk) {          // finished or cancelled
    upOk = false;
    upFile.close();
    if (up.status == UPLOAD_FILE_END && SD.rename(upPath + ".part", upPath)) uploadStatus("Saved " + baseName(upPath));
    else {
      SD.remove(upPath + ".part");
      upFailed++;
      uploadStatus("Upload failed");
    }
  }
}
void uploadDone() {
  if (!allowed()) return;
  reply(upFailed == 0, "not saved");
  upFailed = 0;
}
void transfer() {
  Busy working;
  musicStop();
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  if (!connectWifi()) return;
  pin = String(100000 + esp_random() % 900000);
  tok = String(esp_random(), HEX);
  upFailed = 0;
  WiFi.setSleep(false);   // faster transfers
  cardStale = true;
  server.begin();
  bool named = MDNS.begin("breeos");
  if (named) MDNS.addService("http", "tcp", 80);
  String url = "http://" + WiFi.localIP().toString();
  frame("", LIME, "` stop");
  cv.fillRoundRect(143, 27, 90, 90, 6, WHITE);
  cv.qrcode(url.c_str(), 147, 31, 82, 3);
  text("Scan, or open:", 10, 29, DIM);
  text(url.substring(7), 10, 41, WHITE);
  if (named) text("or breeos.local", 10, 53, DIM);
  text("User:  bree", 10, 69, WHITE);
  text("Code:", 10, 85, DIM);
  text(pin, 46, 82, UI_GOLD, 2);
  show();
  bool quit = false;
  while (!quit) {
    server.handleClient();
    for (auto& k : readKeys(false)) if (k.esc) quit = true;
    delay(5);
  }
  server.stop();
  MDNS.end();
  wifiOff();
}

// ---------- settings ----------

void settings() {
  int sel = 0;
  while (true) {
    String rows[] = {
      "Brightness   " + String(bright),
      "Screen off   " + (sleepSec ? String(sleepSec) + " s" : String("never")),
      "Sleep after  " + (napMin ? String(napMin) + " min" : String("never")),
      "Volume       " + String(volLevel()) + " / 15",
      "Mic boost    " + String(gain) + "x",
      String("Theme        ") + THEMES[accent].name,
      String("Time zone    ") + ZNAMES[zone],
      String("Clock        ") + (h12 ? "12h" : "24h"),
      String("Battery %    ") + (batPct ? "On" : "Off"),
      String("Menu style   ") + (arcMenu ? "List" : "Classic"),
      String("Idle scene   ") + IDLE_SCENES[idleSceneSel],
      "Wi-Fi name   " + ssid.substring(0, 20),
      "Wi-Fi pass   " + String(wpass.length() ? "******" : ""),
      "Sync clock now",
      "Reset settings"};
    frame("", CYAN_, ", / change  Enter edit  ` back");
    int top = max(0, sel - 9);   // scroll to reach the last rows
    for (int i = 0; i < 10; i++) {
      if (i + top == sel) cv.fillRoundRect(8, 26 + i * 9, 224, 10, 3, CYAN_);
      text(rows[i + top], 14, 27 + i * 9, i + top == sel ? BG : WHITE);
    }
    show();
    for (auto& k : readKeys(false)) {
      int d = k.right - k.left;
      if (k.esc) {
        saveSettings();
        setenv("TZ", ZONES[zone], 1);
        tzset();
        return;
      }
      if (k.up) sel = (sel + 14) % 15;
      if (k.down) sel = (sel + 1) % 15;
      if (d && sel == 0) {
        int i = 0;
        while (i < N_BRI - 1 && BRI_LEVELS[i] < bright) i++;
        i = constrain(i + d, 0, N_BRI - 1);
        M5Cardputer.Display.setBrightness(bright = BRI_LEVELS[i]);
      }
      if (d && sel == 1) {
        int i = 0;
        while (i < 4 && SLEEPS[i] != sleepSec) i++;
        sleepSec = SLEEPS[(i + d + 5) % 5];
      }
      if (d && sel == 2) {
        const int NAPS[] = {0, 5, 10, 30};
        int i = 0;
        while (i < 3 && NAPS[i] != napMin) i++;
        napMin = NAPS[(i + d + 4) % 4];
      }
      if (d && sel == 3) { stepVolume(d); M5Cardputer.Speaker.setVolume(volume); }
      if (d && sel == 4) gain = constrain(gain + d, 1, 8);
      if (d && sel == 5) applyTheme(accent = (accent + d + THEME_COUNT) % THEME_COUNT);
      if (d && sel == 6) zone = (zone + d + ZONE_COUNT) % ZONE_COUNT;
      if (d && sel == 7) h12 = !h12;
      if (d && sel == 8) batPct = !batPct;
      if (d && sel == 9) arcMenu = !arcMenu;
      if (d && sel == 10) idleSceneSel = (idleSceneSel + d + IDLE_SCENE_COUNT) % IDLE_SCENE_COUNT;
      if (k.enter && sel == 14 && confirmDelete("Reset all settings?")) {
        prefs.clear();
        WiFi.persistent(true);
        WiFi.mode(WIFI_STA);
        WiFi.disconnect(true, true);   // also erase the Wi-Fi system's saved copy
        // the codec is powered the whole time BreeOS runs -- make sure it's cleanly off
        // before the abrupt ESP.restart(), rather than reset mid-operation and hum until
        // the new boot's setup() gets around to it
        audioOff();
        delay(200);
        ESP.restart();
      }
      // Trying to connect right after picking the network (before a password is even
      // typed) was the bug in 2.4.36: it tied up the radio for a full attempt with a
      // stale/missing password, so the real attempt -- after the password was actually
      // entered -- got silently dropped by startSync()'s "already busy" guard. Only kick
      // a connection off once the password step itself is finished, never before.
      if (k.enter && sel == 11) wifiPick();
      if (k.enter && sel == 12) { if (prompt("Wi-Fi password", wpass, 63) && !timeOk && ssid.length()) { syncTries = 0; startSync(); } }
      if (k.enter && sel == 13 && connectWifi()) {
        toast(clockSet() ? "Clock set" : "No time received", clockSet() ? LIME : UI_PINK);
        wifiOff();
      }
    }
    delay(10);
  }
}

// ---------- home ----------
// ---------- music ----------
bool shuffled = false;
int repeatMode = 0;   // 0 off, 1 repeat one, 2 repeat all
String lower(String v) { v.toLowerCase(); return v; }
bool isAudio(const String& n) {
  String l = lower(n);
  return l.endsWith(".mp3") || l.endsWith(".flac") || l.endsWith(".wav") || l.endsWith(".aac");
}
String baseName(const String& p) { return p.substring(p.lastIndexOf('/') + 1); }
bool byName(const String& a, const String& b) { return strcasecmp(a.c_str(), b.c_str()) < 0; }

void readDir(const String& dir, std::vector<String>& dirs, std::vector<String>& files) {
  File d = SD.open(dir);
  if (!d) return;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = baseName(f.name());
    if (!n.startsWith(".")) {
      if (f.isDirectory()) dirs.push_back(dir + "/" + n);
      else if (isAudio(n)) files.push_back(dir + "/" + n);
    }
    f.close();
  }
  std::sort(dirs.begin(), dirs.end(), byName);
  std::sort(files.begin(), files.end(), byName);
}
void gather(const String& dir, std::vector<String>& out, int depth = 0) {
  std::vector<String> dirs, files;
  readDir(dir, dirs, files);
  for (auto& f : files) if (out.size() < 500) out.push_back(f);
  if (depth < 4) for (auto& d : dirs) gather(d, out, depth + 1);
}
// ---------- favorite songs: one path per line in a plain text file ----------
bool isFavorite(const String& path) {
  File f = SD.open("/favorites.txt");
  if (!f) return false;
  bool found = false;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    l.trim();
    if (l == path) { found = true; break; }
  }
  f.close();
  return found;
}
bool toggleFavorite(const String& path) {   // returns the new state
  std::vector<String> keep;
  File f = SD.open("/favorites.txt");
  bool had = false;
  if (f) {
    while (f.available()) {
      String l = f.readStringUntil('\n');
      l.trim();
      if (!l.length()) continue;
      if (l == path) { had = true; continue; }
      keep.push_back(l);
    }
    f.close();
  }
  if (!had) keep.push_back(path);
  File o = SD.open("/favorites.txt", FILE_WRITE);
  if (o) { for (auto& l : keep) o.println(l); o.close(); }
  return !had;
}
// also quietly drops any favorite whose file no longer exists on the card
void gatherFavorites(std::vector<String>& out) {
  File f = SD.open("/favorites.txt");
  if (!f) return;
  bool stale = false;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    l.trim();
    if (!l.length()) continue;
    if (SD.exists(l)) out.push_back(l);
    else stale = true;
  }
  f.close();
  if (stale) {
    File o = SD.open("/favorites.txt", FILE_WRITE);
    if (o) { for (auto& p : out) o.println(p); o.close(); }
  }
}
// play order; in shuffle mode the chosen track stays first
std::vector<int> makeOrder(int count, int first, int& pos) {
  std::vector<int> o;
  for (int i = 0; i < count; i++) o.push_back(i);
  pos = first;
  if (shuffled) {
    std::swap(o[0], o[first]);
    for (int i = count - 1; i > 1; i--) std::swap(o[i], o[1 + esp_random() % i]);
    pos = 0;
  }
  return o;
}
// ---------- album art ----------
bool imageSize(const String& path, int& w, int& h);   // in the image viewer section
M5Canvas art;
bool artOk = false;
String artFor;

// Copies a picture stored inside an MP3 or FLAC to a hidden file and returns its path
String copyPicture(File& f, uint32_t pos, uint32_t len) {
  static uint8_t buf[1024];
  f.seek(pos);
  int n = f.read(buf, min((uint32_t)sizeof(buf), len));
  for (int i = 0; i + 4 < n; i++) {
    bool jpg = buf[i] == 0xFF && buf[i + 1] == 0xD8 && buf[i + 2] == 0xFF;
    bool png = buf[i] == 0x89 && buf[i + 1] == 'P' && buf[i + 2] == 'N' && buf[i + 3] == 'G';
    if (!jpg && !png) continue;
    uint32_t left = len - i;
    if (left > 1500000) return "";
    String to = jpg ? "/.breeart.jpg" : "/.breeart.png";
    File out = SD.open(to, FILE_WRITE);
    if (!out) return "";
    f.seek(pos + i);
    while (left) {
      int got = f.read(buf, min((uint32_t)sizeof(buf), left));
      if (got <= 0 || out.write(buf, got) != (size_t)got) break;
      left -= got;
    }
    out.close();
    return left ? String("") : to;
  }
  return "";
}
String embeddedArt(const String& path) {
  File f = SD.open(path);
  if (!f) return "";
  uint8_t h[10];
  if (f.read(h, 10) != 10) return "";
  if (!memcmp(h, "ID3", 3)) {
    bool old = h[3] == 2;
    uint32_t end = 10 + ((h[6] << 21) | (h[7] << 14) | (h[8] << 7) | h[9]), pos = 10;
    int head = old ? 6 : 10;
    while (pos + head < end) {
      uint8_t q[10];
      f.seek(pos);
      if (f.read(q, head) != head || !q[0]) break;
      uint32_t len = old ? ((uint32_t)q[3] << 16 | q[4] << 8 | q[5])
                     : h[3] == 4 ? ((uint32_t)q[4] << 21 | q[5] << 14 | q[6] << 7 | q[7])
                                 : ((uint32_t)q[4] << 24 | q[5] << 16 | q[6] << 8 | q[7]);
      if (!len || len > end - pos) break;
      if (!memcmp(q, old ? "PIC" : "APIC", old ? 3 : 4)) return copyPicture(f, pos + head, len);
      pos += head + len;
    }
  } else if (!memcmp(h, "fLaC", 4)) {
    uint32_t pos = 4;
    for (int i = 0; i < 32; i++) {
      uint8_t q[4];
      f.seek(pos);
      if (f.read(q, 4) != 4) break;
      uint32_t len = (uint32_t)q[1] << 16 | q[2] << 8 | q[3];
      if ((q[0] & 0x7F) == 6) return copyPicture(f, pos + 4, len);
      if (q[0] & 0x80) break;
      pos += 4 + len;
    }
  }
  return "";
}
// cover.jpg, folder.jpg and so on; inside an album folder, any picture will do
String folderArt(const String& song) {
  String dir = song.substring(0, song.lastIndexOf('/'));
  File d = SD.open(dir);
  if (!d) return "";
  String any;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    n = n.substring(n.lastIndexOf('/') + 1);
    String l = lower(n);
    bool pic = !n.startsWith(".") && (l.endsWith(".jpg") || l.endsWith(".jpeg") || l.endsWith(".png"));
    f.close();
    if (!pic) continue;
    if (l.startsWith("cover") || l.startsWith("folder") || l.startsWith("front") || l.startsWith("album"))
      return dir + "/" + n;
    if (dir != "/music") any = dir + "/" + n;
  }
  return any;
}
bool drawArt(const String& pic) {
  int w, h;
  if (!pic.length() || !imageSize(pic, w, h)) return false;
  float sc = min(72.0f / w, 72.0f / h);
  art.fillSprite(BLACK);
  if (lower(pic).endsWith(".png")) {
    if (ESP.getMaxAllocHeap() < 50000) return false;   // PNGs need a lot of memory
    return art.drawPngFile(SD, pic.c_str(), 0, 0, 72, 72, 0, 0, sc, sc, middle_center);
  }
  return art.drawJpgFile(SD, pic.c_str(), 0, 0, 72, 72, 0, 0, sc, sc, middle_center);
}
void loadArt(const String& song) {
  if (song == artFor) return;
  artFor = song;
  artOk = false;
  if (!art.getBuffer()) {
    art.setColorDepth(16);
    if (!art.createSprite(72, 72)) return;
  }
  artOk = drawArt(embeddedArt(song)) || drawArt(folderArt(song));
}
void freeArt() {
  art.deleteSprite();
  artFor = "";
  artOk = false;
}

String songTitle(const String& path);
void heart(int x, int y);
void drawRecord(const String& path, float progress, bool paused, float angle, int num, int total) {
  uint16_t a = UI_PURPLE;
  frame(paused ? "Paused" : "", a, ",/ skip  sp pause  r rpt  f fav");
  if (artOk) {
    art.pushSprite(&cv, 14, 30);
    cv.drawRoundRect(12, 28, 76, 76, 4, a);
  } else {          // no cover: the spinning record
    cv.fillCircle(50, 66, 36, BLACK);
    for (int r = 32; r > 16; r -= 5) cv.drawCircle(50, 66, r, CARD);
    cv.fillCircle(50, 66, 13, a);
    cv.fillCircle(50, 66, 2, BG);
    cv.fillCircle(50 + (int)(cosf(angle) * 25), 66 + (int)(sinf(angle) * 25), 3, WHITE);
  }
  String title = songTitle(path);
  for (int i = 0; i < 3 && i * 22 < (int)title.length(); i++)
    text(title.substring(i * 22, i * 22 + 22), 96, 30 + i * 11, WHITE);
  String album = baseName(path.substring(0, path.lastIndexOf('/')));
  text(album.substring(0, 22), 96, 67, DIM);
  text(String(num) + " of " + String(total), 96, 84, a);
  if (shuffled) text("SHUFFLE", 182, 84, LIME);
  if (repeatMode) text(repeatMode == 1 ? "REPEAT 1" : "REPEAT ALL", 150, 96, UI_BLUE);
  if (isFavorite(path)) heart(226, 30);
  cv.fillRoundRect(14, 108, 212, 6, 3, CARD);
  cv.fillRoundRect(14, 108, max(6, (int)(212 * progress)), 6, 3, a);
  show();
}
// The decoder runs in its own task, so music continues on other screens.
enum { M_START = 1, M_STOP, M_NEXT, M_PREV, M_FWD, M_BACK, M_SHUF, M_SWITCH };
QueueHandle_t musicQ;
SemaphoreHandle_t musicLock;
std::vector<String> mList;
std::vector<int> mOrder;
int mPos = 0;
volatile int mNum = 0, mTotal = 0;
volatile float mProgress = 0;
volatile bool mAck = false;
volatile long mOpenAt = 0;    // byte offset openTrack() should seek to on its next open, 0 = start of file
String mPath;
// a weather refresh needs music's decode buffers back (no PSRAM on this chip) --
// these remember enough to pick the same track back up once the user asks for it
bool weatherPausedMusic = false;
long weatherResumePos = 0;
String weatherResumeTitle;
// resuming is async (the UI never waits on the music task): this bridges the gap between
// sending the start command and mActive actually flipping true, so the dashboard doesn't
// flicker back to the greeting for a frame or two while the track reopens
bool musicResuming = false;
uint32_t musicResumeAt = 0;
Out musicOut;                      // static, so its buffers outlive each track
AudioFileSourceSD* mSrc = nullptr;
AudioGenerator* mGen = nullptr;

bool songPlaying() { return mActive && !mPaused; }
String nowPath() {
  xSemaphoreTake(musicLock, portMAX_DELAY);
  String p = mPath;
  xSemaphoreGive(musicLock);
  return p;
}
String songTitle(const String& path) {
  String n = baseName(path);
  n = n.substring(0, n.lastIndexOf('.'));
  int i = 0;
  while (i < 3 && isDigit(n[i])) i++;
  if (!i) return n;
  int j = i;
  while (n[j] == ' ') j++;
  bool mark = n[j] == '.' || n[j] == '-' || n[j] == '_';
  if (mark) j++;
  // only a track number if it looks like one, so "99 Luftballons" stays whole
  if (!(n[0] == '0' && j > i) && !(mark && (n[j] == ' ' || n[j - 1] == '_'))) return n;
  while (n[j] == ' ') j++;
  return j < (int)n.length() ? n.substring(j) : n;
}
void closeTrack(bool cutSound) {
  if (mGen) {
    if (mGen->isRunning()) mGen->stop();
    delete mGen;
    mGen = nullptr;
  }
  delete mSrc;
  mSrc = nullptr;
  if (cutSound) M5Cardputer.Speaker.stop();
}
bool openTrack() {
  for (int tries = 0; tries < 3 && mPos >= 0 && mPos < (int)mOrder.size(); tries++, mPos++) {
    String path = mList[mOrder[mPos]], l = lower(path);
    mSrc = new AudioFileSourceSD(path.c_str());
    bool mp3 = l.endsWith(".mp3");
    if (mp3) mGen = new AudioGeneratorMP3();
    else if (l.endsWith(".wav")) mGen = new AudioGeneratorWAV();
    else if (l.endsWith(".flac")) mGen = new AudioGeneratorFLAC();
    else mGen = new AudioGeneratorAAC();
    if (mp3) {   // jump over the ID3 tag, which can hold large cover art
      uint8_t h[10];
      if (mSrc->read(h, 10) == 10 && !memcmp(h, "ID3", 3))
        mSrc->seek(10 + ((h[6] << 21) | (h[7] << 14) | (h[8] << 7) | h[9]), SEEK_SET);
      else mSrc->seek(0, SEEK_SET);
    }
    if (mOpenAt > 0) { mSrc->seek(mOpenAt, SEEK_SET); mOpenAt = 0; }   // resume spot -- seek before begin(),
                                                                       // never into an already-running decoder
    if (mSrc->isOpen() && mGen->begin(mSrc, &musicOut)) {
      xSemaphoreTake(musicLock, portMAX_DELAY);
      mPath = path;
      xSemaphoreGive(musicLock);
      mNum = mPos + 1;
      mTotal = mOrder.size();
      mProgress = 0;
      return true;
    }
    closeTrack(false);
  }
  return false;
}
void musicTask(void*) {
  for (;;) {
    uint8_t cmd = 0;
    if (xQueueReceive(musicQ, &cmd, mActive ? 0 : portMAX_DELAY)) {
      if (cmd == M_START) { mActive = openTrack(); mAck = true; }
      else if (cmd == M_STOP) { closeTrack(true); mActive = false; mAck = true; }
      // swap straight to a new queue without touching the codec power -- same hot-swap NEXT/PREV already do, no click
      else if (cmd == M_SWITCH) { closeTrack(true); mActive = openTrack(); mAck = true; }
      else if (mActive && (cmd == M_NEXT || cmd == M_PREV)) {
        closeTrack(true);
        mPos = cmd == M_NEXT ? mPos + 1 : max(0, mPos - 1);
        mPaused = false;
        mActive = openTrack();
      } else if (mActive && mSrc && (cmd == M_FWD || cmd == M_BACK)) {
        String l = lower(mPath);
        bool wav = l.endsWith(".wav");
        if (wav || l.endsWith(".mp3")) {
          long step = wav ? 882000 : 160000;
          long to = (long)mSrc->getPos() + (cmd == M_FWD ? step : -step);
          mSrc->seek(constrain(to, wav ? 44L : 0L, (long)mSrc->getSize() - 1), SEEK_SET);
        }
      } else if (mActive && cmd == M_SHUF) {
        mOrder = makeOrder(mList.size(), mOrder[mPos], mPos);
        mNum = mPos + 1;
      }
    }
    if (!mActive) continue;
    if (mPaused) { vTaskDelay(10); continue; }
    if (mGen && mGen->loop()) {
      if (mSrc->getSize()) mProgress = (float)mSrc->getPos() / mSrc->getSize();
    } else {
      closeTrack(false);
      if (repeatMode != 1) mPos++;   // repeat-one: stay on the same track
      mActive = openTrack();
      if (!mActive && repeatMode == 2 && !mOrder.empty()) {   // repeat-all: wrap to the start
        mPos = 0;
        mActive = openTrack();
      }
    }
    vTaskDelay(1);
  }
}
void musicSend(uint8_t cmd) { xQueueSend(musicQ, &cmd, portMAX_DELAY); }
void musicStop() {
  if (mActive) {
    mAck = false;
    musicSend(M_STOP);
    while (!mAck) delay(5);
  }
}
void musicPlay(const std::vector<String>& list, int first) {
  weatherPausedMusic = false;    // a real new play cancels any weather-pause bookkeeping
  // The boot/wake clock sync holds Wi-Fi connected in the background, and on a board with no
  // PSRAM its buffers can leave too little contiguous heap for the MP3 decoder to start --
  // the track opens, fails within the first frame or two, and mActive drops right back to
  // false, which looks like a flash of the player before it bails back to the dashboard. Music
  // wins that fight: free Wi-Fi's memory the moment something actually wants to play.
  if (syncing) { wifiOff(); syncing = false; }
  if (mActive) {   // already playing -- hot-swap to the new queue, same as skipping a track, so the
                    // codec never powers down and back up (that power-cycle is what clicks)
    mList = list;   // safe: the task is between decode steps, not touching these
    mOrder = makeOrder(list.size(), first, mPos);
    mPaused = false;
    mAck = false;
    musicSend(M_SWITCH);
    while (!mAck) delay(5);
    return;
  }
  musicStop();
  mList = list;                  // safe: the task is idle
  mOrder = makeOrder(list.size(), first, mPos);
  mPaused = false;
  ensureSpeaker();   // from this task, so the I2C bus isn't shared
  M5Cardputer.Speaker.setVolume(volume);
  mAck = false;
  musicSend(M_START);
  while (!mAck) delay(5);
}
// stops music to free its decode buffers for a weather fetch, remembering where to pick back up
void pauseMusicForWeather() {
  if (!mActive) return;
  toast("Pausing music to\nrefresh weather...", CYAN_);
  weatherResumeTitle = songTitle(mPath);
  weatherResumePos = mSrc ? (long)mSrc->getPos() : 0;
  weatherPausedMusic = true;
  musicStop();
}
// picks the same track back up at the same spot, once the user asks for it --
// doesn't wait on the music task (it's called from the UI's own key-reading loop,
// which should never block on another task); the resume offset is applied by
// openTrack() itself before the decoder starts, not as a live seek afterward
void resumeMusicAfterWeather() {
  if (!weatherPausedMusic || mList.empty()) return;
  weatherPausedMusic = false;
  mPaused = false;
  mOpenAt = weatherResumePos;
  ensureSpeaker();
  M5Cardputer.Speaker.setVolume(volume);
  musicResuming = true;
  musicResumeAt = millis();
  musicSend(M_START);
}
void musicPoll() {
  static String remembered;
  if (musicResuming && (mActive || millis() - musicResumeAt > 3000)) musicResuming = false;
  if (mActive) {
    String p = nowPath();
    if (p != remembered) { remembered = p; prefs.putString("lastp", p); }
  }
}
void nowPlaying() {
  uint32_t drawn = 0;
  float angle = 0;
  bool leave = false;
  while (mActive && !leave) {
    for (auto& k : readKeys(false)) {
      drawn = 0;
      if (k.enter || k.esc || k.del) leave = true;
      if (k.c == 'x') { musicStop(); leave = true; }
      if (k.c == ' ') mPaused = !mPaused;
      if (k.right) musicSend(M_NEXT);
      if (k.left) musicSend(M_PREV);
      if (k.c == ']') musicSend(M_FWD);
      if (k.c == '[') musicSend(M_BACK);
      if (k.c == 's') {
        shuffled = !shuffled;
        prefs.putBool("shuf", shuffled);
        musicSend(M_SHUF);
      }
      if (k.c == 'r') { repeatMode = (repeatMode + 1) % 3; prefs.putInt("repeat", repeatMode); }
      if (k.c == 'f') toast(toggleFavorite(nowPath()) ? "Added to favorites" : "Removed from favorites", UI_PINK);
      if (k.up) stepVolume(1);
      if (k.down) stepVolume(-1);
      M5Cardputer.Speaker.setVolume(volume);
    }
    if (!leave && millis() - drawn > 150) {
      drawn = millis();
      if (!mPaused) angle += 0.5f;
      String song = nowPath();
      loadArt(song);
      drawRecord(song, mProgress, mPaused, angle, mNum, mTotal);
    }
    delay(10);
  }
  prefs.putInt("vol", volume);
  freeArt();
}
void playQueue(const std::vector<String>& list, int first) {
  if (list.empty()) return toast("No music here", UI_PINK);
  musicPlay(list, first);
  if (!mActive) { audioOff(); return toast("Can't play that", UI_PINK); }
  nowPlaying();
}
// from the home screen: show the player, or start the last song again
void openPlayer() {
  if (mActive) return nowPlaying();
  String last = prefs.getString("lastp", "");
  if (!last.length() || !SD.exists(last)) return toast("Pick a song in Music", UI_GOLD);
  std::vector<String> dirs, files;
  readDir(last.substring(0, last.lastIndexOf('/')), dirs, files);
  for (int i = 0; i < (int)files.size(); i++)
    if (files[i] == last) return playQueue(files, i);
}

void music() {
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  String dir = "/music";
  std::vector<String> dirs, files;
  readDir(dir, dirs, files);
  int sel = 0;
  uint32_t drawn = 0;
  while (true) {
    bool showFav = dir == "/music";
    int favBase = showFav ? 1 : 0;
    int total = 1 + favBase + dirs.size() + files.size(), nd = dirs.size();
    if (millis() - drawn > 3000) {
      drawn = millis();
      String rpt = repeatMode == 1 ? "1" : repeatMode == 2 ? "A" : "-";
      frame(dir == "/music" ? String("") : baseName(dir).substring(0, 14), UI_PURPLE,
            ("p plyr  s:" + String(shuffled ? "on" : "-") + "  r:" + rpt + "  f fav").c_str());
      for (int i = max(0, sel - 4), y = 27; i < total && y < 115; i++, y += 19) {
        bool isFile = i > favBase + nd;
        String fav = isFile && isFavorite(files[i - 1 - favBase - nd]) ? "* " : "";
        String label = i == 0 ? String("> Play all")
                       : showFav && i == 1 ? String("* Favorites")
                       : i <= favBase + nd ? "[" + baseName(dirs[i - 1 - favBase]) + "]"
                       : fav + baseName(files[i - 1 - favBase - nd]);
        cv.fillRoundRect(8, y, 224, 17, 5, i == sel ? UI_PURPLE : CARD);
        text(label.substring(0, 35), 14, y + 5, i == sel ? BG : WHITE);
      }
      show();
    }
    for (auto& k : readKeys(false)) {
      drawn = 0;
      bool moved = false;
      if (k.esc) {
        if (dir == "/music") return;
        dir = dir.substring(0, dir.lastIndexOf('/'));
        moved = true;
      }
      if (k.up) sel = (sel + total - 1) % total;
      if (k.down) sel = (sel + 1) % total;
      if (k.c == 's') { shuffled = !shuffled; prefs.putBool("shuf", shuffled); }
      if (k.c == 'r') { repeatMode = (repeatMode + 1) % 3; prefs.putInt("repeat", repeatMode); }
      if (k.c == 'f' && sel > favBase + nd)
        toast(toggleFavorite(files[sel - 1 - favBase - nd]) ? "Added to favorites" : "Removed from favorites", UI_PINK);
      if (k.c == 'p') openPlayer();
      if (k.enter) {
        if (sel == 0) {
          std::vector<String> all;
          gather(dir, all);
          playQueue(all, shuffled && all.size() ? esp_random() % all.size() : 0);
        } else if (showFav && sel == 1) {
          std::vector<String> favs;
          gatherFavorites(favs);
          if (favs.empty()) toast("No favorites yet\nPress f on a song", UI_GOLD);
          else playQueue(favs, shuffled && favs.size() ? esp_random() % favs.size() : 0);
        } else if (sel <= favBase + nd) { dir = dirs[sel - 1 - favBase]; moved = true; }
        else playQueue(files, sel - 1 - favBase - nd);
      }
      if (moved) {
        dirs.clear();
        files.clear();
        readDir(dir, dirs, files);
        sel = 0;
        break;
      }
    }
    delay(10);
  }
}

// ---------- weather (data: open-meteo.com) ----------
String httpGet(const String& url) {
  HTTPClient http;
  http.setTimeout(8000);
  String body;
  if (http.begin(url)) {
    if (http.GET() == 200) body = http.getString();
    http.end();
  }
  return body;
}
// number `index` of "key", searching from `from`
float jsonNum(const String& j, int from, const char* key, int index = 0) {
  int i = j.indexOf(String("\"") + key + "\":", from);
  if (i < 0) return NAN;
  i += strlen(key) + 3;
  if (j[i] == '[') i++;
  while (index-- > 0) i = j.indexOf(',', i) + 1;
  return j.substring(i, i + 12).toFloat();
}
String jsonStr(const String& j, const char* key) {
  String k = String("\"") + key + "\":";
  int i = j.indexOf(k);
  if (i < 0) return "";
  i += k.length();
  while (j[i] == ' ') i++;   // some services put a space after the colon
  if (j[i] != '"') return "";
  i++;
  return j.substring(i, j.indexOf('"', i));
}
const char* sky(int c) {
  if (c == 0) return "Clear";
  if (c <= 2) return "Partly cloudy";
  if (c == 3) return "Cloudy";
  if (c <= 48) return "Foggy";
  if (c <= 67 || (c >= 80 && c <= 82)) return "Rainy";
  if (c <= 86) return "Snowy";
  return "Stormy";
}
void skyIcon(int x, int y, int code, bool day) {
  bool clear = code <= 1, partly = code == 2;
  bool snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
  if (clear || partly) {                       // sun or moon
    cv.fillCircle(x, y, 17, day ? UI_GOLD : WHITE);
    if (!day) cv.fillCircle(x + 8, y - 6, 14, BG);
  }
  if (!clear) {                                // cloud
    int cy = partly ? y + 10 : y;
    uint16_t col = code >= 51 ? DIM : WHITE;
    cv.fillCircle(x - 10, cy + 2, 10, col);
    cv.fillCircle(x + 3, cy - 5, 14, col);
    cv.fillCircle(x + 15, cy + 3, 9, col);
    cv.fillRoundRect(x - 20, cy + 2, 44, 11, 5, col);
    if (code >= 51 && !snow)
      for (int i = 0; i < 3; i++) cv.fillRoundRect(x - 11 + i * 11, cy + 17, 3, 8, 1, CYAN_);
    if (snow)
      for (int i = 0; i < 3; i++) cv.fillCircle(x - 10 + i * 11, cy + 20, 2, WHITE);
  }
  // a small happy face
  int fy = clear ? y : (partly ? y + 12 : y + 3);
  cv.fillCircle(x - 5, fy, 2, BG);
  cv.fillCircle(x + 7, fy, 2, BG);
  cv.drawFastHLine(x - 1, fy + 5, 5, BG);
}

struct Place { String label; float lat, lon; bool us; };

// Returns true once a location has been chosen and saved
bool chooseLocation() {
  String q = "";
  if (!prompt("City or ZIP code", q, 30)) return false;
  q.trim();
  int comma = q.indexOf(',');
  if (comma >= 0) q.remove(comma);   // the list below shows the state
  if (!q.length() || !connectWifi()) return false;
  frame("", CYAN_, "");
  text("Searching...", 84, 62, WHITE);
  show();
  bool zip = q.length() == 5;
  for (int i = 0; i < (int)q.length(); i++) if (!isDigit(q[i])) zip = false;
  std::vector<Place> found;
  if (zip) {
    String j = httpGet("http://api.zippopotam.us/us/" + q);
    String name = jsonStr(j, "place name"), lat = jsonStr(j, "latitude"), lon = jsonStr(j, "longitude");
    if (name.length() && lat.length())
      found.push_back({name + ", " + jsonStr(j, "state abbreviation"), lat.toFloat(), lon.toFloat(), true});
  } else {
    String e = q;
    e.replace(" ", "%20");
    String j = httpGet("http://geocoding-api.open-meteo.com/v1/search?count=10&name=" + e);
    for (int at = j.indexOf("{\"id\":"); at >= 0;) {
      int next = j.indexOf("{\"id\":", at + 1);
      String r = next < 0 ? j.substring(at) : j.substring(at, next);
      bool us = jsonStr(r, "country_code") == "US";
      String label = jsonStr(r, "name"), region = jsonStr(r, "admin1");
      if (region.length()) label += ", " + region;
      if (!us) label += ", " + jsonStr(r, "country_code");
      found.push_back({label, jsonNum(r, 0, "latitude"), jsonNum(r, 0, "longitude"), us});
      at = next;
    }
    std::stable_sort(found.begin(), found.end(), [](const Place& a, const Place& b) { return a.us && !b.us; });
  }
  wifiOff();
  if (found.empty()) { toast("No place found", UI_PINK); return false; }
  int sel = 0;
  bool redraw = true, pick = found.size() == 1;
  while (!pick) {
    if (redraw) {
      redraw = false;
      frame("Which one?", CYAN_, "; . move   Enter pick   ` back");
      for (int i = max(0, sel - 4), y = 27; i < (int)found.size() && y < 115; i++, y += 19) {
        cv.fillRoundRect(8, y, 224, 17, 5, i == sel ? CYAN_ : CARD);
        text(found[i].label.substring(0, 35), 14, y + 5, i == sel ? BG : WHITE);
      }
      show();
    }
    for (auto& k : readKeys(false)) {
      redraw = true;
      if (k.esc) return false;
      if (k.up) sel = (sel + found.size() - 1) % found.size();
      if (k.down) sel = (sel + 1) % found.size();
      if (k.enter) pick = true;
    }
    delay(10);
  }
  prefs.putString("wname", found[sel].label);
  prefs.putFloat("wlat", found[sel].lat);
  prefs.putFloat("wlon", found[sel].lon);
  return true;
}

// text item `index` of a "key":["a","b"] list
String jsonItem(const String& j, int from, const char* key, int index) {
  int i = j.indexOf(String("\"") + key + "\":[", from);
  if (i < 0) return "";
  i = j.indexOf('"', i + strlen(key) + 4);
  while (i >= 0 && index-- > 0) i = j.indexOf('"', j.indexOf('"', i + 1) + 1);
  if (i < 0) return "";
  return j.substring(i + 1, j.indexOf('"', i + 1));
}
String whole(float v) { return isnan(v) ? String("-") : String((int)roundf(v)); }
String dayName(const String& date) {   // "2026-12-22" -> "Tue"
  struct tm t = {};
  t.tm_year = date.substring(0, 4).toInt() - 1900;
  t.tm_mon = date.substring(5, 7).toInt() - 1;
  t.tm_mday = date.substring(8, 10).toInt();
  t.tm_hour = 12;
  mktime(&t);
  char b[8];
  strftime(b, sizeof(b), "%a", &t);
  return b;
}
String sunTime(const String& iso) {   // "2026-12-22T07:25" -> "7:25 AM"
  if (iso.length() < 16) return "-";
  int h = iso.substring(11, 13).toInt();
  String m = iso.substring(13, 16);
  if (!h12) return iso.substring(11, 16);
  return String(h % 12 ? h % 12 : 12) + m + (h < 12 ? " AM" : " PM");
}
String compass(float deg) {
  if (isnan(deg)) return "";
  const char* d[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return d[(int)((deg + 22.5f) / 45) % 8];
}

String weatherStamp;

void drawWeather(const String& j, int page, bool metric) {
  int cur = j.indexOf("\"current\":{"), day = j.indexOf("\"daily\":{");
  frame("", CYAN_, ",/ page  Tab place  u F/C  ` back");
  if (cur < 0 || day < 0) {
    text("Couldn't get weather", 60, 58, WHITE);
    text("r to try again", 78, 74, DIM);
    show();
    return;
  }
  if (page == 0) {
    int code = jsonNum(j, cur, "weather_code");
    skyIcon(46, 48, code, jsonNum(j, cur, "is_day") > 0);
    text(whole(jsonNum(j, cur, "temperature_2m")) + (metric ? "C" : "F"), 92, 29, WHITE, 3);
    text(sky(code), 92, 56, CYAN_);
    text(prefs.getString("wname", "").substring(0, 23), 92, 68, DIM);
    const char* names[] = {"High", "Low", "Rain"};
    String values[] = {whole(jsonNum(j, day, "temperature_2m_max")), whole(jsonNum(j, day, "temperature_2m_min")),
                       whole(jsonNum(j, day, "precipitation_probability_max")) + "%"};
    for (int i = 0; i < 3; i++) {
      int x = 8 + i * 76;
      cv.fillRoundRect(x, 79, 72, 32, 7, CARD);
      text(names[i], x + 36 - strlen(names[i]) * 3, 83, DIM);
      text(values[i], x + 36 - values[i].length() * 6, 93, i == 2 ? CYAN_ : UI_GOLD, 2);
    }
  } else if (page == 1) {
    String speed = metric ? " kmh" : " mph";
    const char* names[] = {"Feels", "Humid", "Wind", "Gusts", "Rain", "UV", "Rise", "Set"};
    String values[] = {whole(jsonNum(j, cur, "apparent_temperature")) + (metric ? "C" : "F"),
                       whole(jsonNum(j, cur, "relative_humidity_2m")) + "%",
                       String(),   // wind, filled in below
                       whole(jsonNum(j, cur, "wind_gusts_10m")) + speed,
                       whole(jsonNum(j, day, "precipitation_probability_max")) + "%",
                       whole(jsonNum(j, day, "uv_index_max")),
                       sunTime(jsonItem(j, day, "sunrise", 0)),
                       sunTime(jsonItem(j, day, "sunset", 0))};
    values[2] = whole(jsonNum(j, cur, "wind_speed_10m")) + speed.substring(1) + " " + compass(jsonNum(j, cur, "wind_direction_10m"));
    for (int i = 0; i < 8; i++) {
      int x = 8 + (i % 2) * 114, y = 26 + (i / 2) * 21;
      cv.fillRoundRect(x, y, 110, 19, 5, CARD);
      text(names[i], x + 6, y + 6, DIM);
      text(values[i], x + 104 - values[i].length() * 6, y + 6, WHITE);
    }
  } else {
    for (int i = 0; i < 7; i++) {
      int y = 25 + i * 12;
      if (i % 2 == 0) cv.fillRoundRect(6, y - 2, 228, 12, 3, CARD);
      text(i == 0 ? String("Today") : dayName(jsonItem(j, day, "time", i)), 10, y, CYAN_);
      text(String(sky(jsonNum(j, day, "weather_code", i))), 48, y, WHITE);
      String rain = whole(jsonNum(j, day, "precipitation_probability_max", i)) + "%";
      text(rain, 162 - rain.length() * 6, y, DIM);
      String t = whole(jsonNum(j, day, "temperature_2m_max", i)) + " / " + whole(jsonNum(j, day, "temperature_2m_min", i));
      text(t, 228 - t.length() * 6, y, UI_GOLD);
    }
  }
  String credit = "Open-Meteo.com" + (weatherStamp.length() ? "  " + weatherStamp : String(""));
  text(credit, 120 - credit.length() * 3, 113, DIM);
  show();
}

uint32_t fetchedAt = 0;   // last download since startup
String weatherKey(bool metric) {
  return String(prefs.getFloat("wlat"), 4) + "," + String(prefs.getFloat("wlon"), 4) + (metric ? "m" : "f");
}
// Wi-Fi must already be connected
bool fetchForecast(bool metric) {
  String got = httpGet("http://api.open-meteo.com/v1/forecast?latitude=" + String(prefs.getFloat("wlat"), 4) +
                       "&longitude=" + String(prefs.getFloat("wlon"), 4) +
                       "&current=temperature_2m,weather_code,is_day,apparent_temperature,relative_humidity_2m,"
                       "wind_speed_10m,wind_direction_10m,wind_gusts_10m" +
                       "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,"
                       "uv_index_max,sunrise,sunset&forecast_days=7&timezone=auto" +
                       (metric ? "" : "&temperature_unit=fahrenheit&wind_speed_unit=mph"));
  if (got.indexOf("\"current\":{") < 0 || got.indexOf("\"daily\":{") < 0) return false;
  fetchedAt = millis();
  prefs.putString("wkey", weatherKey(metric));
  prefs.putString("wj", got);
  prefs.putULong("wat", clockSet() ? time(nullptr) : 0);
  return true;
}
void refreshHomeWeather() {
  if (!prefs.isKey("wname")) return;
  bool metric = prefs.getBool("metric", false);
  time_t when = prefs.getULong("wat", 0);
  if (prefs.getString("wkey", "") == weatherKey(metric) && clockSet() && when && time(nullptr) - when < 1800) return;
  fetchForecast(metric);
}

void weather() {
  bool metric = prefs.getBool("metric", false);
  if (!prefs.isKey("wname") && !chooseLocation()) return;
  int page = 0;
  bool refresh = true, force = false;
  while (refresh) {
    refresh = false;
    String key = String(prefs.getFloat("wlat"), 4) + "," + String(prefs.getFloat("wlon"), 4) + (metric ? "m" : "f");
    bool same = prefs.getString("wkey", "") == key;
    String j = same ? prefs.getString("wj", "") : String("");
    time_t when = same ? (time_t)prefs.getULong("wat", 0) : 0;
    bool fresh = j.length() && ((fetchedAt && millis() - fetchedAt < 1800000UL) ||
                                (clockSet() && when && time(nullptr) - when < 1800));
    if (force || !fresh) {
      pauseMusicForWeather();
      if (connectWifi()) {
        frame("", CYAN_, "");
        text("Checking the sky...", 63, 62, WHITE);
        show();
        if (fetchForecast(metric)) {
          j = prefs.getString("wj", "");
          when = prefs.getULong("wat", 0);
        } else toast("Couldn't update\nHeap: " + String(ESP.getFreeHeap() / 1024) + " KB", UI_PINK);
        wifiOff();
      }
    }
    force = false;
    weatherStamp = when ? stamp(h12 ? "%b %d %I:%M %p" : "%b %d %H:%M", when) : String("");
    bool back = false, redraw = true;
    while (!refresh && !back) {
      if (redraw) { redraw = false; drawWeather(j, page, metric); }
      for (auto& k : readKeys(false)) {
        redraw = true;
        if (k.esc) back = true;
        if (k.left) page = (page + 2) % 3;
        if (k.right) page = (page + 1) % 3;
        if (k.c == 'r') refresh = force = true;
        if (k.c == 'u') { metric = !metric; prefs.putBool("metric", metric); refresh = true; }
        if (k.tab) { chooseLocation(); refresh = true; }
      }
      delay(10);
    }
  }
}

// ---------- system dashboard + commands ----------
#define BREE_VERSION "2.4.97"
String sizeText(uint64_t b) {
  if (b >= 1000000000ULL) return String(b / 1e9, 1) + " GB";
  return String((uint32_t)(b / 1000000)) + " MB";
}
String uptimeText() {
  uint32_t t = millis() / 1000;
  char b[24];
  snprintf(b, sizeof(b), "%lud %02lu:%02lu:%02lu", t / 86400, t / 3600 % 24, t / 60 % 60, t % 60);
  return b;
}
std::vector<String> runCommand(const String& cmd, const String& card) {
  String batt = "Battery: " + String(M5Cardputer.Power.getBatteryLevel()) + "%  " +
                String(M5Cardputer.Power.getBatteryVoltage() / 1000.0, 2) + " V";
  if (cmd == "battery") return {batt};
  if (cmd == "uptime") return {"Up " + uptimeText()};
  if (cmd == "memory") return {"Free heap:     " + String(ESP.getFreeHeap() / 1024) + " KB",
                               "Lowest free:   " + String(ESP.getMinFreeHeap() / 1024) + " KB",
                               "Biggest block: " + String(ESP.getMaxAllocHeap() / 1024) + " KB",
                               "Total heap:    " + String(ESP.getHeapSize() / 1024) + " KB"};
  if (cmd == "sysinfo") return {};   // shown on the main screen
  if (cmd == "time") return {clockSet() ? stamp("%A, %b %d %Y") : String("Clock not synced yet"),
                             clockSet() ? stamp(h12 ? "%I:%M:%S %p" : "%H:%M:%S") : String("")};
  if (cmd == "storage") return {card};
  if (cmd == "wifi" || cmd == "ip") {   // Wi-Fi is normally off, so connect briefly
    if (!connectWifi()) return {"Not connected"};
    std::vector<String> r;
    if (cmd == "ip") r = {"IP:      " + WiFi.localIP().toString(), "Gateway: " + WiFi.gatewayIP().toString()};
    else r = {"Connected to " + WiFi.SSID(), "Signal: " + String(WiFi.RSSI()) + " dBm"};
    wifiOff();
    return r;
  }
  if (cmd == "help") return {"battery  uptime  memory", "wifi     ip      time", "storage"};
  return {"Unknown command: " + cmd, "Type help"};
}
void systemApp() {
  frame("", LIME, "");
  text("Reading SD card...", 66, 62, WHITE);
  show();
  String card = "SD: not detected";
  if (sdOk || mountSD()) card = "SD: " + sizeText(SD.totalBytes() - SD.usedBytes()) + " free of " + sizeText(SD.totalBytes());
  String in;
  std::vector<String> out;
  uint32_t drawn = 0;
  while (true) {
    for (auto& k : readKeys(true)) {
      drawn = 0;
      if (k.esc) {
        if (out.empty()) return;
        out.clear();
      }
      if (k.c && in.length() < 20) in += k.c;
      if (k.del && in.length()) in.remove(in.length() - 1);
      if (k.enter && in.length()) {
        in.trim();
        in.toLowerCase();
        out = runCommand(in, card);
        in = "";
      }
    }
    if (!drawn || millis() - drawn > 1000) {
      drawn = millis();
      frame("", LIME, "type help for commands    ` back");
      std::vector<String> lines = out;
      int gap = 11;
      if (lines.empty()) {
        gap = 9;
        lines = {"BreeOS " BREE_VERSION "  built " __DATE__,
                 String(ESP.getChipModel()) + "  " + String(ESP.getChipCores()) + " x " + String(ESP.getCpuFreqMHz()) + " MHz",
                 "Flash " + String(ESP.getFlashChipSize() / 1048576) + " MB, firmware " + String(ESP.getSketchSize() / 1024) + " KB",
                 String("SDK ") + ESP.getSdkVersion(),
                 "Battery: " + String(M5Cardputer.Power.getBatteryLevel()) + "%", card,
                 "Wi-Fi: " + (ssid.length() ? "off, saved " + ssid.substring(0, 16) : String("not set up")),
                 "Uptime: " + uptimeText(),
                 "Memory: " + String(ESP.getFreeHeap() / 1024) + " KB free"};
      }
      for (int i = 0; i < (int)lines.size() && i < 9; i++) text(lines[i].substring(0, 37), 10, 25 + i * gap, WHITE);
      cv.fillRoundRect(8, 105, 224, 15, 5, CARD);
      text("> " + in + "_", 14, 109, LIME);
      show();
    }
    delay(10);
  }
}

// ---------- image viewer ----------
File gifFile;
float gifScale = 1;
int gifX = 0, gifY = 0;
void* gifOpen(const char* name, int32_t* size) {
  gifFile = SD.open(name);
  if (!gifFile) return nullptr;
  *size = gifFile.size();
  return &gifFile;
}
void gifClose(void* h) { if (h) static_cast<File*>(h)->close(); }
int32_t gifRead(GIFFILE* g, uint8_t* buf, int32_t len) {
  File* f = static_cast<File*>(g->fHandle);
  int32_t n = min(len, g->iSize - g->iPos);
  if (n <= 0) return 0;
  n = f->read(buf, n);
  g->iPos = f->position();
  return n;
}
int32_t gifSeek(GIFFILE* g, int32_t pos) {
  File* f = static_cast<File*>(g->fHandle);
  f->seek(pos);
  g->iPos = f->position();
  return g->iPos;
}
void gifDraw(GIFDRAW* d) {
  int dy = gifY + (int)((d->iY + d->y) * gifScale);
  int dot = max(1, (int)ceilf(gifScale));
  for (int x = 0; x < d->iWidth; x++) {
    uint8_t c = d->pPixels[x];
    if (d->ucHasTransparency && c == d->ucTransparent) {
      if (d->ucDisposalMethod != 2) continue;
      c = d->ucBackground;
    }
    cv.fillRect(gifX + (int)((d->iX + x) * gifScale), dy, dot, dot, d->pPalette[c]);
  }
}
// width and height from the file header; false if it can't be shown
bool imageSize(const String& path, int& w, int& h) {
  File f = SD.open(path);
  if (!f) return false;
  uint8_t b[26] = {0};
  f.read(b, 26);
  auto be = [](const uint8_t* p) { return (int)((uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]); };
  auto le = [](const uint8_t* p) { return (int)((uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]); };
  w = h = 0;
  if (b[0] == 0x89 && b[1] == 'P') { w = be(b + 16); h = be(b + 20); }
  else if (b[0] == 'B' && b[1] == 'M') { w = le(b + 18); h = abs(le(b + 22)); }
  else if (b[0] == 0xFF && b[1] == 0xD8) {
    f.seek(2);
    while (f.available()) {
      if (f.read() != 0xFF) continue;
      int m = f.read();
      while (m == 0xFF) m = f.read();
      if (m == 0x01 || (m >= 0xD0 && m <= 0xD9)) continue;
      int hi = f.read(), len = (hi << 8) | f.read();
      if (m == 0xC0 || m == 0xC1) {
        uint8_t s[5];
        f.read(s, 5);
        h = s[1] << 8 | s[2];
        w = s[3] << 8 | s[4];
        break;
      }
      if (m == 0xC2 || len < 2) break;   // progressive JPEGs aren't supported
      f.seek(f.position() + len - 2);
    }
  }
  f.close();
  return w > 0 && h > 0;
}
void viewImages(std::vector<String> list, int i) {
  if (list.empty()) { toast("No pictures yet", UI_PINK); return; }
  bool label = true, quit = false, zoomed = false;
  while (!quit) {
    String path = list[i], l = lower(path);
    int step = 0;
    auto caption = [&]() {
      if (!label) return;
      cv.fillRect(0, 124, 240, 11, BLACK);
      text(String(i + 1) + "/" + String(list.size()) + "  " + baseName(path).substring(0, 30), 4, 126, WHITE);
    };
    auto keys = [&]() {
      for (auto& k : readKeys(false)) {
        if (k.esc || k.enter) quit = true;
        if (k.right) step = 1;
        if (k.left) step = -1;
        if (k.c == ' ') { label = !label; step = 2; }   // redraw
        if (k.c == 'z' && !l.endsWith(".gif")) { zoomed = !zoomed; step = 2; }
        if (k.del) {
          bool removed = confirmDelete("Delete this picture?");
          if (removed) {
            SD.remove(path);
            list.erase(list.begin() + i);
            if (list.empty()) { quit = true; return; }
            if (i >= (int)list.size()) i = list.size() - 1;
          }
          step = 2;   // redraw either way: the next photo, or this one again, with the loading box so it's clear something happened
        }
      }
    };
    cv.fillRoundRect(60, 52, 120, 30, 8, CARD);   // over whatever is on screen now
    cv.drawRoundRect(60, 52, 120, 30, 8, CYAN_);
    text("Loading...", 90, 63, WHITE);
    show();
    uint32_t loadStart = millis();
    cv.fillSprite(BLACK);
    AnimatedGIF* gif = nullptr;
    bool ok = false;
    if (l.endsWith(".gif")) {
      gif = new AnimatedGIF();
      gif->begin(GIF_PALETTE_RGB565_LE);
      ok = gif->open(path.c_str(), gifOpen, gifClose, gifRead, gifSeek, gifDraw);
      if (ok) {
        gifScale = min(1.0f, min(240.0f / gif->getCanvasWidth(), 135.0f / gif->getCanvasHeight()));
        gifX = (240 - (int)(gif->getCanvasWidth() * gifScale)) / 2;
        gifY = (135 - (int)(gif->getCanvasHeight() * gifScale)) / 2;
      }
    } else {
      int w, h;
      ok = imageSize(path, w, h);
      if (ok) {
        float sc = min(240.0f / w, 135.0f / h);
        sc = zoomed ? sc * 2.0f : min(1.0f, sc);
        if (l.endsWith(".png")) cv.drawPngFile(SD, path.c_str(), 0, 0, 240, 135, 0, 0, sc, sc, middle_center);
        else if (l.endsWith(".bmp")) cv.drawBmpFile(SD, path.c_str(), 0, 0, 240, 135, 0, 0, sc, sc, middle_center);
        else cv.drawJpgFile(SD, path.c_str(), 0, 0, 240, 135, 0, 0, sc, sc, middle_center);
      }
    }
    if (!ok) text("Can't show this picture", 51, 62, UI_PINK);
    if (!gif || !ok) { caption(); show(); }
    if (millis() - loadStart > 250) flushKeys();   // no skipping ahead from extra presses
    while (!quit && !step) {
      if (gif && ok) {
        uint32_t start = millis();
        int ms = 0, more = gif->playFrame(false, &ms);
        caption();
        show();
        if (more < 0) ok = false;
        else if (!more) gif->reset();
        do { keys(); delay(5); } while (!quit && !step && millis() - start < (uint32_t)max(ms, 20));
      } else { keys(); delay(10); }
    }
    if (gif) { gif->close(); delete gif; }
    if (step == 1 || step == -1) i = (i + step + list.size()) % list.size();
  }
}
void gatherImages(const String& dir, std::vector<String>& out, int depth = 0) {
  std::vector<String> dirs, files;
  listDir(dir, dirs, files);
  for (auto& f : files) if (isImage(f) && out.size() < 300) out.push_back(f);
  if (depth < 3) for (auto& d : dirs) gatherImages(d, out, depth + 1);
}
void photos() {
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  std::vector<String> all;
  gatherImages("/images", all);
  gatherImages("/screenshots", all);
  viewImages(all, 0);
}

// ---------- file manager ----------
uint64_t cardTotal = 0, cardFree = 0;
bool cardStale = true;
void readCard() {
  if (!cardStale || !sdOk) return;
  cardTotal = SD.totalBytes();
  cardFree = cardTotal - SD.usedBytes();
  cardStale = false;
}
String fileSize(uint64_t b) {
  if (b >= 1000000000ULL) return String(b / 1e9, 1) + " GB";
  if (b >= 1000000ULL) return String(b / 1e6, 1) + " MB";
  if (b >= 1000) return String((uint32_t)(b / 1000)) + " KB";
  return String((uint32_t)b) + " B";
}
String joinPath(const String& dir, const String& name) { return (dir == "/" ? String("") : dir) + "/" + name; }
String parentDir(const String& p) { int i = p.lastIndexOf('/'); return i <= 0 ? String("/") : p.substring(0, i); }
bool isDir(const String& p) { File f = SD.open(p); return f && f.isDirectory(); }
bool isText(const String& n) {
  String l = lower(n);
  for (const char* e : {".txt", ".md", ".log", ".csv", ".json", ".ini", ".cfg", ".py", ".cpp", ".h"})
    if (l.endsWith(e)) return true;
  return false;
}
int pickList(const String& title, const std::vector<String>& items) {
  int sel = 0, n = items.size();
  bool redraw = true;
  while (true) {
    if (redraw) {
      redraw = false;
      frame(title, CYAN_, "; . move   Enter pick   ` back");
      for (int i = max(0, sel - 4), y = 27; i < n && y < 115; i++, y += 19) {
        cv.fillRoundRect(8, y, 224, 17, 5, i == sel ? CYAN_ : CARD);
        text(items[i].substring(0, 35), 14, y + 5, i == sel ? BG : WHITE);
      }
      show();
    }
    for (auto& k : readKeys(false)) {
      redraw = true;
      if (k.esc) return -1;
      if (k.up) sel = (sel + n - 1) % n;
      if (k.down) sel = (sel + 1) % n;
      if (k.enter) return sel;
    }
    delay(10);
  }
}
void showLines(const String& title, const std::vector<String>& lines) {
  frame(title, CYAN_, "` back");
  for (int i = 0; i < (int)lines.size() && i < 8; i++) text(lines[i].substring(0, 37), 10, 28 + i * 11, WHITE);
  show();
  while (true) {
    for (auto& k : readKeys(false)) if (k.esc || k.enter) return;
    delay(10);
  }
}
void storageScreen() {
  cardStale = true;
  frame("", CYAN_, "` back");
  text("Reading card...", 75, 62, WHITE);
  show();
  readCard();
  frame("", CYAN_, "` back");
  int used = cardTotal ? (int)(216 * (cardTotal - cardFree) / cardTotal) : 0;
  text("Total  " + fileSize(cardTotal), 12, 32, WHITE);
  text("Used   " + fileSize(cardTotal - cardFree), 12, 46, UI_PINK);
  text("Free   " + fileSize(cardFree), 12, 60, LIME);
  cv.fillRoundRect(12, 80, 216, 14, 7, CARD);
  cv.fillRoundRect(12, 80, max(14, used), 14, 7, UI_PINK);
  show();
  while (true) {
    for (auto& k : readKeys(false)) if (k.esc || k.enter) return;
    delay(10);
  }
}
void treeSize(const String& p, uint64_t& bytes, int& count, int depth = 0) {
  std::vector<String> dirs, files;
  listDir(p, dirs, files);
  for (auto& f : files) { File x = SD.open(f); if (x) bytes += x.size(); count++; }
  if (depth < 6) for (auto& d : dirs) { count++; treeSize(d, bytes, count, depth + 1); }
}
void fileInfo(const String& p) {
  File f = SD.open(p);
  if (!f) return;
  bool dir = f.isDirectory();
  uint64_t bytes = dir ? 0 : f.size();
  time_t when = f.getLastWrite();
  f.close();
  int count = 0;
  if (dir) treeSize(p, bytes, count);
  std::vector<String> lines = {baseName(p), "In " + parentDir(p),
                               String(dir ? "Folder, " + String(count) + " items" : String("File")),
                               "Size " + fileSize(bytes)};
  if (when > 1700000000) lines.push_back("Changed " + stamp(h12 ? "%b %d %Y %I:%M %p" : "%b %d %Y %H:%M", when));
  showLines("", lines);
}
bool removeTree(const String& p, int depth) {
  if (!isDir(p)) return SD.remove(p);
  if (depth > 8) return false;
  File d = SD.open(p);
  std::vector<String> all;   // includes hidden files, so the folder can be emptied
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String n = f.name();
    all.push_back(joinPath(p, n.substring(n.lastIndexOf('/') + 1)));
    f.close();
  }
  d.close();
  for (auto& c : all) removeTree(c, depth + 1);
  return SD.rmdir(p);
}
bool copyTree(const String& from, const String& to, int depth = 0) {
  if (isDir(from)) {
    if (depth > 6 || !SD.mkdir(to)) return false;
    std::vector<String> dirs, files;
    listDir(from, dirs, files);
    bool ok = true;
    for (auto& x : files) ok &= copyTree(x, joinPath(to, baseName(x)), depth + 1);
    for (auto& x : dirs) ok &= copyTree(x, joinPath(to, baseName(x)), depth + 1);
    return ok;
  }
  File in = SD.open(from), out = SD.open(to, FILE_WRITE);
  if (!in || !out) return false;
  static uint8_t buf[2048];
  bool ok = true;
  for (int n; ok && (n = in.read(buf, sizeof(buf))) > 0;) ok = out.write(buf, n) == (size_t)n;
  in.close();
  out.close();
  if (!ok) SD.remove(to);
  return ok;
}
void textView(const String& path) {
  File f = SD.open(path);
  if (!f) return;
  size_t size = f.size();
  std::vector<String> lines = {""};
  for (int i = 0; i < 8000 && f.available(); i++) {
    char c = f.read();
    if (c == '\r') continue;
    if (c == '\n') { lines.push_back(""); continue; }
    if (lines.back().length() >= 36) lines.push_back("");
    lines.back() += (c == '\t') ? ' ' : c;
  }
  f.close();
  int top = 0, last = max(0, (int)lines.size() - 9);
  bool redraw = true;
  while (true) {
    if (redraw) {
      redraw = false;
      frame(baseName(path).substring(0, 14), UI_GOLD, size <= 8000 ? "; . scroll   e edit   ` back" : "preview only   ; . scroll  ` back");
      for (int i = top; i < (int)lines.size() && i < top + 9; i++) text(lines[i], 10, 27 + (i - top) * 10, WHITE);
      show();
    }
    for (auto& k : readKeys(false)) {
      redraw = true;
      if (k.esc) return;
      if (k.up) top = max(0, top - 4);
      if (k.down) top = min(last, top + 4);
      if (k.c == 'e' && size <= 8000) { edit(path); return; }
    }
    delay(10);
  }
}
void openFile(const String& path, const std::vector<String>& files) {
  if (isImage(path) || isAudio(path)) {
    bool pic = isImage(path);
    std::vector<String> same;
    int at = 0;
    for (auto& x : files)
      if (pic ? isImage(x) : isAudio(x)) {
        if (x == path) at = same.size();
        same.push_back(x);
      }
    if (pic) viewImages(same, at);
    else playQueue(same, at);
  } else if (isText(path)) textView(path);
  else fileInfo(path);
}
void fileManager() {
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  static String clip;
  static bool cut = false;
  String dir = "/";
  std::vector<String> dirs, files;
  int sel = 0;
  bool reload = true, redraw = true;
  while (true) {
    if (reload) {
      reload = false;
      redraw = true;
      dirs.clear();
      files.clear();
      listDir(dir, dirs, files);
    }
    int nd = dirs.size(), total = nd + files.size();
    sel = constrain(sel, 0, max(0, total - 1));
    String cur = !total ? String("") : sel < nd ? dirs[sel] : files[sel - nd];
    if (redraw) {
      redraw = false;
      frame(dir == "/" ? String("") : baseName(dir).substring(0, 14), CYAN_, "Enter open   m menu   ` back");
      if (!total) text("Empty folder. Press m", 57, 62, DIM);
      for (int i = max(0, sel - 4), y = 27; i < total && y < 115; i++, y += 19) {
        String p = i < nd ? dirs[i] : files[i - nd];
        bool on = i == sel;
        cv.fillRoundRect(8, y, 224, 17, 5, on ? CYAN_ : CARD);
        uint16_t icon = on ? BG : i < nd ? UI_GOLD : isImage(p) ? LIME : isAudio(p) ? UI_PINK : WHITE;
        if (i < nd) { cv.fillRect(14, y + 4, 5, 2, icon); cv.fillRoundRect(14, y + 5, 12, 8, 1, icon); }
        else cv.drawRect(16, y + 3, 8, 11, icon);
        String size;
        if (i >= nd) { File f = SD.open(p); if (f) size = fileSize(f.size()); }
        text(baseName(p).substring(0, 26), 31, y + 5, on ? BG : WHITE);
        text(size, 227 - size.length() * 6, y + 5, on ? BG : DIM);
      }
      show();
    }
    for (auto& k : readKeys(false)) {
      redraw = true;
      String act;
      if (k.esc) {
        if (dir == "/") return;
        dir = parentDir(dir);
        sel = 0;
        reload = true;
      }
      if (k.up && total) sel = (sel + total - 1) % total;
      if (k.down && total) sel = (sel + 1) % total;
      if (k.enter && total) act = "Open";
      if (k.del && total) act = "Delete";
      if (k.c == 'r' && total) act = "Rename";
      if (k.c == 'n') act = "New folder";
      if (k.c == 'i' && total) act = "Info";
      if (k.c == 'm') {
        std::vector<String> menu;
        if (total) menu = {"Open", "Info", "Rename", "Copy", "Cut", "Delete"};
        if (clip.length()) menu.push_back("Paste");
        menu.push_back("New folder");
        menu.push_back("Storage");
        int m = pickList("Actions", menu);
        if (m >= 0) act = menu[m];
      }
      if (!act.length()) continue;
      if (act == "Delete" || act == "Rename" || act == "Paste") musicStop();
      if (act == "Open") {
        if (sel < nd) { dir = cur; sel = 0; }
        else openFile(cur, files);
      } else if (act == "Info") fileInfo(cur);
      else if (act == "Storage") storageScreen();
      else if (act == "Copy" || act == "Cut") {
        clip = cur;
        cut = act == "Cut";
        toast(cut ? "Cut. Now paste it" : "Copied. Now paste it", LIME);
      } else if (act == "Delete") {
        if (confirmDelete(sel < nd ? "Delete whole folder?" : "Delete this file?")) {
          if (!removeTree(cur)) toast("Couldn't delete", UI_PINK);
          for (const char* d : {"/rec", "/notes", "/music", "/images"}) SD.mkdir(d);
        }
      } else if (act == "Rename" || act == "New folder") {
        String name = act == "Rename" ? baseName(cur) : String("");
        if (prompt(act, name, 40)) {
          name = cleanName(name);
          String to = joinPath(dir, name);
          if (!name.length()) toast("Name is empty", UI_PINK);
          else if (act == "New folder") { if (!SD.mkdir(to)) toast("Couldn't create it", UI_PINK); }
          else if (to != cur && (SD.exists(to) || !SD.rename(cur, to))) toast("Couldn't rename", UI_PINK);
        }
      } else if (act == "Paste") {
        String name = baseName(clip), to = joinPath(dir, name);
        int dot = name.lastIndexOf('.');
        String stem = dot > 0 ? name.substring(0, dot) : name, ext = dot > 0 ? name.substring(dot) : String("");
        for (int i = 2; SD.exists(to) && to != clip && i < 100; i++) to = joinPath(dir, stem + "_" + String(i) + ext);
        if (to == clip && !cut) to = joinPath(dir, stem + "_copy" + ext);
        bool ok = false;
        if (dir == clip || dir.startsWith(clip + "/")) toast("Can't paste inside itself", UI_PINK);
        else if (cut && to == clip) ok = true;
        else {
          frame("Pasting", CYAN_, "");
          text("Please wait...", 78, 62, WHITE);
          show();
          ok = !SD.exists(to) && (cut ? SD.rename(clip, to) : copyTree(clip, to));
          if (!ok) toast("Paste failed", UI_PINK);
        }
        if (ok && cut) clip = "";
      }
      cardStale = true;
      reload = true;
      break;
    }
    delay(10);
  }
}

// ---------- home dashboard ----------
void miniSky(int x, int y, int code, bool day) {
  if (code <= 2) {
    cv.fillCircle(x, y, 8, day ? UI_GOLD : WHITE);
    if (!day) cv.fillCircle(x + 4, y - 3, 7, CARD);
  }
  if (code >= 2) {
    uint16_t c = code >= 51 ? DIM : WHITE;
    cv.fillCircle(x - 3, y + 3, 5, c);
    cv.fillCircle(x + 3, y + 1, 7, c);
    cv.fillRoundRect(x - 8, y + 3, 19, 6, 3, c);
    if (code >= 51) for (int i = 0; i < 3; i++) cv.fillRect(x - 5 + i * 6, y + 11, 2, 4, CYAN_);
  }
}
// Sprout, the home screen buddy
int sproutAct = 0;           // 1 pet, 2 snack, 3 jump, 4 chat
uint32_t sproutUntil = 0;
String sproutSays;
void sproutDo(int act) {
  sproutAct = act;
  sproutUntil = millis() + 2500;
  if (act == 1) {
    int love = prefs.getInt("love", 0) + 1;
    prefs.putInt("love", love);
    sproutSays = love == 25 ? "Look, I bloomed!" : love < 25 ? "Hehe, that tickles!" : "I like you too!";
  } else if (act == 2) sproutSays = "Nom nom! Yummy cookie";
  else if (act == 3) sproutSays = "Wheee!";
  else {
    const char* lines[] = {"Had any water lately?", "Record me a secret!", "You're doing great.",
                           "Stretch break?", "Play me a song?", "Write that idea down!",
                           "I grew a new leaf. Maybe.", "Hi! I was thinking of you."};
    sproutSays = lines[esp_random() % 8];
  }
}
void heart(int x, int y) {
  cv.fillCircle(x - 2, y, 2, UI_PINK);
  cv.fillCircle(x + 2, y, 2, UI_PINK);
  cv.fillTriangle(x - 4, y + 1, x + 4, y + 1, x, y + 5, UI_PINK);
}
void sprout(int x, int y, bool asleep, bool worried, bool rain) {
  int act = millis() < sproutUntil ? sproutAct : 0;
  bool music = mActive, dancing = mActive && !mPaused;
  if (music || act) asleep = false;
  uint16_t body = rgb(150, 235, 170);
  uint32_t t = millis();
  y += (t / 700) % 2;
  if (dancing) {
    x += (int)(sinf(t / 160.0f) * 4);
    y -= (int)(fabsf(sinf(t / 160.0f)) * 3);
  }
  if (act == 3) y -= (int)(fabsf(sinf(t / 130.0f)) * 9);
  // two little leaves instead of one, so it doesn't lean lopsided
  cv.fillRect(x - 1, y - 24, 3, 7, LIME);
  cv.fillEllipse(x + 7, y - 24, 7, 4, LIME);
  cv.fillEllipse(x - 6, y - 22, 5, 3, LIME);
  if (prefs.getInt("love", 0) >= 25) {   // flower, earned with pets
    for (int k = 0; k < 5; k++) cv.fillCircle(x + (int)(cosf(k * 1.257f) * 4), y - 25 + (int)(sinf(k * 1.257f) * 4), 3, UI_PINK);
    cv.fillCircle(x, y - 25, 2, UI_GOLD);
  }
  cv.fillCircle(x, y, 19, body);
  cv.fillEllipse(x, y + 9, 11, 7, rgb(200, 250, 210));   // soft belly patch
  // eyes: big, round, and always carrying a little sparkle
  bool happy = act == 1 || (dancing && (t / 1800) % 2);
  bool blink = !asleep && !happy && t % 4000 < 200;
  if (happy) {
    for (int ex : {x - 7, x + 7}) {
      cv.drawLine(ex - 3, y - 2, ex, y - 5, BG);
      cv.drawLine(ex, y - 5, ex + 3, y - 2, BG);
    }
  } else if (asleep || blink) {
    cv.fillRect(x - 10, y - 3, 6, 2, BG);
    cv.fillRect(x + 5, y - 3, 6, 2, BG);
  } else {
    int look = (t / 5000) % 3 - 1;   // glances around
    for (int ex : {x - 7 + look, x + 7 + look}) {
      cv.fillCircle(ex, y - 3, 4, BG);
      cv.fillCircle(ex - 1, y - 5, 2, WHITE);   // sparkle, top-left of each eye
      cv.fillCircle(ex + 2, y - 1, 1, WHITE);   // tiny second glint
    }
  }
  cv.fillCircle(x - 12, y + 4, 3, UI_PINK);
  cv.fillCircle(x + 12, y + 4, 3, UI_PINK);
  // mouth
  if (act == 2) cv.fillCircle(x, y + 8, (t / 200) % 2 ? 4 : 2, BG);
  else if (worried) cv.drawCircle(x, y + 9, 3, BG);
  else if (asleep) cv.fillRect(x - 2, y + 7, 5, 2, BG);
  else { cv.fillRect(x - 3, y + 6, 7, 2, BG); cv.fillRect(x - 1, y + 8, 3, 2, BG); }

  if (music) {   // headphones
    cv.fillArc(x, y - 2, 20, 23, 180, 360, UI_GOLD);
    cv.fillRoundRect(x - 25, y - 9, 8, 16, 3, UI_PINK);
    cv.fillRoundRect(x + 18, y - 9, 8, 16, 3, UI_PINK);
  }
  if (dancing) {   // floating notes
    for (int k = 0; k < 2; k++) {
      int rise = (t / 60 + k * 14) % 28, nx = x - 34 + k * 7, ny = y + 14 - rise;
      cv.fillCircle(nx, ny, 2, CYAN_);
      cv.drawFastVLine(nx + 2, ny - 7, 7, CYAN_);
      cv.drawFastHLine(nx + 2, ny - 7, 4, CYAN_);
    }
  }
  if (act == 1) for (int k = 0; k < 3; k++) heart(x + 24 + (k % 2) * 7, y + 10 - (int)((t / 50 + k * 11) % 32));
  if (act == 2) {   // cookie
    cv.fillCircle(x - 26, y + 9, 7, rgb(200, 145, 80));
    cv.fillCircle(x - 28, y + 7, 1, BG);
    cv.fillCircle(x - 24, y + 10, 1, BG);
    if ((t / 400) % 2) cv.fillCircle(x - 20, y + 6, 3, BG);
  }
  if (asleep) { text("z", x + 20, y - 14, WHITE); text("Z", x + 27, y - 24, WHITE, 1); }
  else if (rain && !music && !act) {   // little umbrella
    cv.fillArc(x + 24, y - 6, 0, 12, 180, 360, UI_PINK);
    cv.drawFastVLine(x + 24, y - 6, 20, WHITE);
  }
}
// once Wi-Fi/weather are set up, the card echoes the sky -- falling rain or drifting snow
// depending on what's actually happening outside, drawn behind everything else
void weatherAmbient(int code, bool rain, bool snow) {
  uint32_t t = millis();
  if (rain) {
    for (int k = 0; k < 7; k++) {
      int dx = (k * 37) % 230;
      int dy = (int)((t / 6 + k * 53) % 140);
      cv.drawLine(dx, dy, dx - 3, dy + 8, shade(CYAN_, 0.5f));
    }
  } else if (snow) {
    for (int k = 0; k < 9; k++) {
      int dx = (k * 29 + (int)(sinf(t / 900.0f + k) * 8)) % 232;
      int dy = (int)((t / 18 + k * 47) % 140);
      cv.fillCircle(dx, dy, 1, shade(WHITE, 0.55f));
    }
  }
}
// before Wi-Fi/weather are set up: the clock corner cycles through a small gallery of
// pixel-primitive animations instead of sitting on one fixed scene -- a handful of stars
// drifting slowly through a quiet night sky -- soft motion, a gentle twinkle, and only
// the faintest connecting lines, so it reads as calm company for Sprout rather than a
// technical diagram. Confined to this corner, so it's never in the way once a clock
// shows up. (All of the scenes below share that same confinement.)
void sceneConstellation() {
  const int cx = 95, cy = 30;
  const int N = 7;
  const float baseR[] = {55, 32, 66, 22, 46, 38, 60};
  const float speeds[] = {0.12f, -0.17f, 0.09f, 0.22f, -0.14f, 0.19f, -0.1f};
  const float phase[] = {0.0f, 1.1f, 2.3f, 3.4f, 4.5f, 5.3f, 0.6f};
  float t = millis() / 1000.0f;
  float xs[N], ys[N];
  for (int k = 0; k < N; k++) {
    float a = t * speeds[k] + phase[k];
    float r = baseR[k] + 6.0f * sinf(t * 0.18f + k * 1.7f);   // the radius itself breathes slowly
    xs[k] = cx + cosf(a) * r;
    ys[k] = cy + sinf(a) * r * 0.32f;
  }
  // one faint line per star to its neighbor -- barely-there constellation lines, not a web
  for (int k = 0; k < N; k++) {
    int n = (k + 1) % N;
    cv.drawLine(xs[k], ys[k], xs[n], ys[n], shade(CYAN_, 0.16f));
  }
  for (int k = 0; k < N; k++) {
    float twinkle = 0.4f + 0.6f * (0.5f + 0.5f * sinf(t * (0.5f + 0.13f * k) + k * 2.1f));
    uint16_t col = (k % 3 == 0) ? UI_GOLD : (k % 3 == 1) ? CYAN_ : UI_PINK;
    int size = (k % 2 == 0) ? 2 : 1;   // a mix of near- and far-looking stars
    cv.fillCircle((int)xs[k], (int)ys[k], size, shade(col, twinkle));
  }
}
// a tiny sun with a few planets on clean, steady orbits -- more orderly and mechanical
// than the constellation's drifting stars, a deliberate change of pace between scenes
void sceneSolarSystem() {
  const int cx = 95, cy = 30;
  const int N = 4;
  const float orbitRx[] = {16, 28, 42, 58};
  const uint16_t cols[] = {CYAN_, UI_PINK, LIME, UI_PURPLE};
  float t = millis() / 1000.0f;
  for (int k = 0; k < N; k++) cv.drawEllipse(cx, cy, (int)orbitRx[k], (int)(orbitRx[k] * 0.34f), shade(DIM, 0.35f));
  cv.fillCircle(cx, cy, 4, UI_GOLD);
  const float speeds[] = {1.4f, 0.9f, 0.55f, 0.35f};
  for (int k = 0; k < N; k++) {
    float a = t * speeds[k];
    int x = cx + (int)(cosf(a) * orbitRx[k]);
    int y = cy + (int)(sinf(a) * orbitRx[k] * 0.34f);
    cv.fillCircle(x, y, k == 2 ? 3 : 2, cols[k]);
  }
}
// little glowing dots drifting around independently, each on its own slow wander
void sceneFireflies() {
  const int N = 9;
  float t = millis() / 1000.0f;
  for (int k = 0; k < N; k++) {
    int x = 20 + (int)(150 * (0.5f + 0.5f * sinf(t * (0.1f + 0.02f * k) + k * 2.3f)));
    int y = 8 + (int)(44 * (0.5f + 0.5f * sinf(t * (0.14f + 0.015f * k) + k * 4.1f)));
    float glow = 0.35f + 0.65f * (0.5f + 0.5f * sinf(t * (0.6f + 0.08f * k) + k));
    cv.fillCircle(x, y, 1, shade(UI_GOLD, glow));
  }
}
// a quiet field of still stars, with one shooting star crossing the corner every few seconds
// grass, a soft sun, swaying trees and a bush, a butterfly, drifting leaves, birds
// crossing overhead, and animals wandering across every so often, alternating which way
// they're headed -- the whole bare corner as one proper little outdoor scene, not a
// rotating gallery.
void sceneGarden() {
  float t = millis() / 1000.0f;
  // real green, pinned to actual RGB values -- LIME is a theme slot and isn't
  // guaranteed to be green at all depending on the active theme, which is exactly
  // why the grass and tree caps were showing up blue
  const uint16_t leafGreen = rgb(70, 190, 95), leafDark = rgb(42, 145, 68);
  // a soft sun tucked in the corner
  cv.fillCircle(168, 12, 7, shade(UI_GOLD, 0.5f));
  cv.fillCircle(168, 12, 4, shade(UI_GOLD, 0.85f));
  // a solid ground line so the grass looks rooted, then blades standing up from it,
  // swaying only at the tip -- not a scatter of floating diagonal lines
  cv.fillRect(14, 54, 166, 2, leafDark);
  for (int x = 14; x < 180; x += 5) {
    float sway = sinf(t * 0.6f + x * 0.15f) * 1.3f;
    cv.drawLine(x, 54, x + (int)sway, 49, leafGreen);
  }
  // flowers tucked in among the blades
  const uint8_t fx[] = {24, 48, 72, 88, 96, 118, 140, 156, 164};
  const uint8_t fy[] = {53, 51, 52, 54, 51, 53, 52, 54, 51};
  for (int k = 0; k < 9; k++) cv.fillCircle(fx[k], fy[k], 1, k % 3 == 0 ? UI_GOLD : k % 3 == 1 ? UI_PINK : CYAN_);
  // two trees and a low bush, canopies swaying opposite each other
  auto tree = [&](int x, float phase, int size) {
    float sway = sinf(t * 0.5f + phase) * 2.0f;
    cv.fillRect(x - 1, 50 - size * 2, 3, size * 2, UI_SAND);
    cv.fillCircle(x + (int)sway, 48 - size * 2, size, leafGreen);
    cv.fillCircle(x + (int)sway - size * 0.7f, 50 - size * 2, (int)(size * 0.75f), leafDark);
    cv.fillCircle(x + (int)sway + size * 0.7f, 50 - size * 2, (int)(size * 0.75f), leafDark);
  };
  tree(30, 0.0f, 8);
  tree(160, 3.1f, 6);
  float bushSway = sinf(t * 0.5f + 1.6f) * 1.2f;
  cv.fillCircle(118 + (int)bushSway, 50, 5, leafDark);
  // a leaf drifting down from the big tree every so often, zigzagging on the way
  uint32_t lt = millis() % 6000;
  if (lt < 3600) {
    float p = lt / 3600.0f;
    float lx = 30 + sinf(p * 10.0f) * 6.0f, ly = 30 + p * 24;
    cv.fillCircle((int)lx, (int)ly, 1, shade(UI_GOLD, 1.0f - p * 0.3f));
  }
  // a butterfly fluttering a loose, wandering path near the flowers
  float bfx = 90 + sinf(t * 0.9f) * 40 + cosf(t * 0.5f) * 15;
  float bfy = 38 + cosf(t * 1.3f) * 8;
  bool wingUp = (millis() / 150) % 2;
  uint16_t wingCol = UI_PINK;
  cv.fillCircle((int)bfx - 2, (int)bfy - (wingUp ? 2 : 0), 2, wingCol);
  cv.fillCircle((int)bfx + 2, (int)bfy - (wingUp ? 2 : 0), 2, wingCol);
  // a couple of birds crossing the top edge at different times, wings flapping
  for (int b = 0; b < 2; b++) {
    uint32_t period = b ? 9000 : 7000;
    uint32_t bt = (millis() + b * 3000) % period;
    if (bt < 2200) {
      float p = bt / 2200.0f;
      int bx = (int)(10 + p * 170), by = 8 + b * 10 + (int)(4 * sinf(p * 6.0f));
      bool up = (millis() / 120) % 2;
      cv.drawLine(bx - 4, by, bx, by - (up ? 3 : 1), DIM);
      cv.drawLine(bx, by - (up ? 3 : 1), bx + 4, by, DIM);
    }
  }
  // an animal wandering across the grass every so often -- a different critter each
  // pass, picked from three simple silhouettes, alternating which direction it's headed
  uint32_t walkCycle = 11000;
  uint32_t wt = millis() % walkCycle;
  if (wt < 5500) {
    float p = wt / 5500.0f;
    int pass = millis() / walkCycle;
    bool rightward = pass % 2;
    float pp = rightward ? p : 1.0f - p;
    int ax = (int)(10 + pp * 170), ay = 50;
    bool step = (millis() / 180) % 2;
    int which = pass % 3;
    if (which == 0) {   // round little critter, big ears
      cv.fillCircle(ax, ay - 3, 3, UI_ORANGE);
      cv.fillCircle(ax - 2, ay - 8, 2, UI_ORANGE);
      cv.fillCircle(ax + 2, ay - 8, 2, UI_ORANGE);
    } else if (which == 1) {   // bird pecking along the ground
      cv.fillCircle(ax, ay - 3, 3, CYAN_);
      cv.fillTriangle(ax + 3, ay - 3, ax + 7, ay - (step ? 1 : 3), ax + 3, ay - 1, CYAN_);
    } else {   // low, long-bodied critter with a tail
      cv.fillRect(ax - 4, ay - 5, 9, 4, UI_PURPLE);
      cv.fillCircle(ax + 5, ay - 3, 2, UI_PURPLE);
      cv.drawLine(ax - 4, ay - 3, ax - 8, ay - 6, UI_PURPLE);
    }
    cv.drawFastVLine(ax - 2, ay, step ? 3 : 2, DIM);
    cv.drawFastVLine(ax + 2, ay, step ? 2 : 3, DIM);
  }
}
// a handful of bubbles rising at their own pace, fading out as they near the top
void sceneBubbles() {
  const int N = 6;
  float t = millis() / 1000.0f;
  for (int k = 0; k < N; k++) {
    float cyc = fmodf(t * (0.15f + 0.03f * k) + k * 1.7f, 1.0f);
    int x = 20 + k * 24, y = (int)(54 - cyc * 50), r = 2 + (k % 3);
    float fade = cyc > 0.85f ? (1.0f - cyc) / 0.15f : 1.0f;
    cv.drawCircle(x, y, r, shade(CYAN_, 0.5f * fade));
  }
}
// picks whichever scene is set in Settings -- no more rotation, just a fixed choice
void idleScene() {
  switch (idleSceneSel) {
    case 0: sceneGarden(); break;
    case 1: sceneConstellation(); break;
    case 2: sceneSolarSystem(); break;
    case 3: sceneFireflies(); break;
    case 4: sceneBubbles(); break;
  }
}
// a live LED-ladder equalizer, shown in place of the clock/weather corner for as long as
// a track is actually playing -- real levels tapped straight from the decoder (curLevel,
// above), not a fake animation. A grid of square cells per column, lighting up from the
// bottom: green for the lower cells, gold near the top, pink/red only at the very peak,
// with unlit cells left dimly visible so the grid itself always reads as a shape, not just
// the lit part. There's no real per-column frequency split on this hardware (that would
// need an FFT this board can't spare the cycles/memory for), so every column follows the
// same current level -- but each with its own fixed weight and its own smoothing speed, so
// they don't all move in lockstep. That's enough to read as lively rather than robotic,
// and -- critically -- it's all driven by the live number, not a scrolling history, so it
// reacts immediately instead of looking laggy. Works whether or not Wi-Fi/weather are set
// up, since it takes over the same corner either of those would otherwise use.
void sceneVisualizer() {
  const int cols = VIS_BARS, rows = 6;
  const int cellW = 11, cellH = 6, gapX = 2, gapY = 2, x0 = 14, y0 = 4;
  // a fixed per-column weight and smoothing rate, so columns react to the same level at
  // slightly different strengths/speeds instead of all moving as one identical block
  const float weight[] = {0.7f, 1.0f, 0.85f, 1.15f, 0.9f, 1.2f, 0.75f, 1.05f, 0.95f, 1.1f, 0.8f, 1.0f};
  const float speed[] = {0.5f, 0.35f, 0.6f, 0.3f, 0.55f, 0.4f, 0.65f, 0.3f, 0.5f, 0.4f, 0.6f, 0.35f};
  static float colVal[VIS_BARS] = {0};
  for (int k = 0; k < cols; k++) {
    float target = curLevel * weight[k];
    colVal[k] += (target - colVal[k]) * speed[k];   // fast-ish rise and fall, no scrolling
    int h = constrain((int)colVal[k], 0, 46);
    int lit = constrain((h * rows) / 46, 0, rows);
    int cx = x0 + k * (cellW + gapX);
    for (int r = 0; r < rows; r++) {
      int cy = y0 + (rows - 1 - r) * (cellH + gapY);   // r = 0 is the bottom row
      bool on = r < lit;
      uint16_t col = r >= rows - 1 ? UI_PINK : r >= rows - 2 ? UI_GOLD : LIME;
      cv.fillRect(cx, cy, cellW, cellH, on ? col : shade(DIM, 0.3f));
    }
  }
}
void dashboard() {
  cv.fillSprite(BG);
  bool weatherSetUp = prefs.isKey("wname");
  // figure out weather state first so the ambient scene can be drawn before anything
  // else -- it needs to sit behind the clock/weather/battery text, not over it
  bool metric = prefs.getBool("metric", false), rain = false, snow = false;
  String j = prefs.isKey("wname") && prefs.getString("wkey", "") == weatherKey(metric) ? prefs.getString("wj", "") : String("");
  time_t when = prefs.getULong("wat", 0);
  bool recent = (fetchedAt && millis() - fetchedAt < 10800000UL) || (clockSet() && when && time(nullptr) - when < 10800);
  int c = j.indexOf("\"current\":{");
  bool haveWeather = c >= 0 && recent;
  int code = 0;
  if (haveWeather) {
    code = jsonNum(j, c, "weather_code");
    rain = (code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95;
    snow = (code >= 71 && code <= 77) || code == 85 || code == 86;
  }
  // a track playing takes over the clock digits for a live visualizer -- but weather's
  // actual readout lives lower in this same column and always stays visible regardless
  bool showViz = mActive && !mPaused;
  if (haveWeather && !showViz) weatherAmbient(code, rain, snow);
  if (showViz) {
    sceneVisualizer();
  } else if (!haveWeather && !clockSet() && !weatherSetUp) {
    idleScene();   // nothing configured at all: the rotating gallery behind Sprout and co.
  }
  cv.drawRoundRect(0, 0, 240, 135, 8, UI_PINK);
  cv.drawRoundRect(1, 1, 238, 133, 7, UI_PINK);
  int hour = -1;
  if (clockSet()) hour = stamp("%H").toInt();
  if (!showViz) {
    if (clockSet()) {
      String t = stamp(h12 ? "%I:%M" : "%H:%M");
      if (h12 && t[0] == '0') t.remove(0, 1);
      text(t, 12, 12, WHITE, 4);
      if (h12) text(stamp("%p"), 16 + t.length() * 24, 33, DIM);
      text(stamp("%A, %b %d"), 13, 49, UI_PINK);
    } else if (syncing) {
      text("Getting the time...", 13, 24, UI_PINK);
    }
  }

  // no boxes, no labels -- the icon and the numbers already say what they are. unconditional
  // on showViz: this readout lives below the visualizer's grid and should never disappear
  // just because a track is playing
  if (haveWeather) {
    miniSky(23, 81, code, jsonNum(j, c, "is_day") > 0);
    text(whole(jsonNum(j, c, "temperature_2m")) + (metric ? "C" : "F"), 42, 73, WHITE, 2);
    text(String(sky(code)).substring(0, 16), 14, 98, DIM);
  } else if (weatherSetUp) {
    text("Weather", 14, 74, DIM);
    text("r to update", 14, 92, WHITE);
  }
  // weather not set up at all: no placeholder text here -- battery/storage below take
  // the full width instead of leaving this quadrant looking empty/unfinished

  int bat = constrain((int)M5Cardputer.Power.getBatteryLevel(), 0, 100);
  if (haveWeather || weatherSetUp) {
    // segmented meters instead of a smooth fill, to match the top-bar battery readout
    text("Bat " + String(bat) + "%", 128, 69, WHITE);
    int batSegs = (bat * 10 + 50) / 100;
    for (int k = 0; k < 10; k++) cv.fillRect(128 + k * 9, 80, 7, 5, k < batSegs ? (batLow ? UI_PINK : LIME) : shade(UI_PINK, 0.15f));
    text(!sdOk ? String("No SD card") : fileSize(cardFree) + " free", 128, 91, WHITE);
    int useSegs = (sdOk && cardTotal) ? (int)(10 * (cardTotal - cardFree) / cardTotal) : 0;
    for (int k = 0; k < 10; k++) cv.fillRect(128 + k * 9, 102, 7, 5, k < useSegs ? UI_PINK : shade(UI_PINK, 0.15f));
  } else {
    // no weather configured -- nothing competing for the left side, so battery and
    // storage take the full card width, bigger text, longer bars
    text("Battery " + String(bat) + "%", 14, 69, WHITE);
    int batSegs = (bat * 23 + 50) / 100;
    for (int k = 0; k < 23; k++) cv.fillRect(14 + k * 9, 80, 7, 5, k < batSegs ? (batLow ? UI_PINK : LIME) : shade(UI_PINK, 0.15f));
    text(!sdOk ? String("No SD card") : fileSize(cardFree) + " free", 14, 91, WHITE);
    int useSegs = (sdOk && cardTotal) ? (int)(23 * (cardTotal - cardFree) / cardTotal) : 0;
    for (int k = 0; k < 23; k++) cv.fillRect(14 + k * 9, 102, 7, 5, k < useSegs ? UI_PINK : shade(UI_PINK, 0.15f));
  }

  bool night = hour >= 22 || (hour >= 0 && hour < 6);
  sprout(197, 33, night, batLow, rain);
  const char* msg = batLow ? "I'm getting hungry..." : night ? "Sweet dreams" : rain ? "Take an umbrella!"
                    : hour < 0 ? "Nice to see you" : hour < 12 ? "Good morning!" : hour < 17 ? "Good afternoon!" : "Good evening!";
  // one line at the bottom: Sprout talking, a warning, the song, or a greeting
  const int y = 119;
  if (millis() < sproutUntil || batLow || (!mActive && !weatherPausedMusic && !musicResuming)) {
    String say = millis() < sproutUntil ? sproutSays
                 : !batLow && millis() < 10000 ? String("Press i for help") : String(msg);
    text(say, 120 - say.length() * 3, y, UI_GOLD);
  } else {
    bool pausedLook = mPaused || weatherPausedMusic || (musicResuming && !mActive);
    String line = mActive ? songTitle(nowPath()) : weatherResumeTitle;
    if (pausedLook) line = "Paused: " + line;
    if (line.length() > 33) {   // scroll long titles
      String loop = line + "    ";
      int at = (millis() / 300) % loop.length();
      line = (loop + loop).substring(at, at + 33);
    }
    int x = 120 - (line.length() * 6 + 12) / 2;
    uint16_t c = pausedLook ? DIM : CYAN_;
    cv.fillCircle(x + 2, y + 6, 2, c);   // little music note
    cv.drawFastVLine(x + 4, y - 1, 7, c);
    cv.drawFastHLine(x + 4, y - 1, 4, c);
    text(line, x + 12, y, c);
  }
  show();
}
void homeHelp() {
  showLines("", {", /  or Enter   open the menu",
                          "p   music player    space  pause",
                          "x   stop music      ; .    volume",
                          "h   pet Sprout      f      feed",
                          "j   jump            c      chat",
                          "r   refresh weather",
                          "G0  screenshot",
                          "hold G0 rotate   G0 wake from sleep"});
}

// Bruce-style: no card behind it at all -- just the icon, solid in one accent, floating
// on plain black, exactly like its own single-app picker screen.
void home(int sel) {
  const char* names[] = {"Recorder", "Notepad", "Music", "Transfer", "Settings", "Weather", "System", "Files", "Photos"};
  uint16_t c = UI_PINK;
  frame("", c, ", left    ` home    right /");
  if (sel == 0) {            // sound wave
    const int bars[] = {12, 24, 40, 28, 44, 20, 12};
    for (int k = 0; k < 7; k++) cv.fillRoundRect(90 + k * 9, 56 - bars[k] / 2, 6, bars[k], 3, c);
  } else if (sel == 1) {     // notepad
    cv.fillRoundRect(103, 32, 34, 46, 5, c);
    for (int y = 41; y <= 65; y += 8) cv.fillRect(109, y, 22, 3, BG);
  } else if (sel == 2) {     // music note
    cv.fillCircle(106, 72, 9, c);
    cv.fillCircle(132, 66, 9, c);
    cv.fillRect(111, 40, 5, 32, c);
    cv.fillRect(137, 34, 5, 32, c);
    cv.fillTriangle(111, 40, 141, 34, 141, 43, c);
    cv.fillTriangle(111, 40, 111, 49, 141, 43, c);
  } else if (sel == 3) {     // up and down arrows
    cv.fillTriangle(96, 50, 108, 34, 120, 50, c);
    cv.fillRect(104, 50, 8, 26, c);
    cv.fillTriangle(120, 62, 132, 78, 144, 62, c);
    cv.fillRect(128, 36, 8, 26, c);
  } else if (sel == 5) {     // sun and cloud
    cv.fillCircle(132, 46, 13, c);
    cv.fillCircle(105, 64, 11, c);
    cv.fillCircle(119, 57, 15, c);
    cv.fillRoundRect(94, 62, 50, 14, 7, c);
  } else if (sel == 6) {     // little monitor
    cv.fillRoundRect(92, 34, 56, 38, 6, c);
    cv.fillRect(114, 72, 12, 6, c);
    cv.fillRect(104, 77, 32, 4, c);
    for (int k = 0; k < 4; k++) cv.fillRect(102 + k * 10, 64 - (k * 7) % 19 - 5, 6, (k * 7) % 19 + 5, BG);
  } else if (sel == 7) {     // folder
    cv.fillRoundRect(94, 36, 22, 10, 3, c);
    cv.fillRoundRect(94, 42, 52, 35, 5, c);
    cv.fillRect(99, 51, 42, 3, BG);
  } else if (sel == 8) {     // picture
    cv.fillRoundRect(94, 35, 52, 43, 5, c);
    cv.fillCircle(132, 47, 5, BG);
    cv.fillTriangle(99, 72, 115, 50, 131, 72, BG);
    cv.fillTriangle(118, 72, 129, 58, 141, 72, BG);
  } else {                   // cogwheel -- a real gear has an axle hole in the middle
    for (int k = 0; k < 8; k++) {
      float t = k * 0.7854f, in = 0.30f, out = 0.19f;   // half-width of each tooth at base and tip
      int ax = 120 + roundf(cosf(t - in) * 16), ay = 56 + roundf(sinf(t - in) * 16);
      int bx = 120 + roundf(cosf(t + in) * 16), by = 56 + roundf(sinf(t + in) * 16);
      int cx = 120 + roundf(cosf(t + out) * 24), cy = 56 + roundf(sinf(t + out) * 24);
      int dx = 120 + roundf(cosf(t - out) * 24), dy = 56 + roundf(sinf(t - out) * 24);
      cv.fillTriangle(ax, ay, bx, by, cx, cy, c);
      cv.fillTriangle(ax, ay, cx, cy, dx, dy, c);
    }
    cv.fillCircle(120, 56, 18, c);
    cv.fillCircle(120, 56, 7, BG);
  }
  text(names[sel], 120 - strlen(names[sel]) * 6, 92, WHITE, 2);
  text("<", 11, 60, c, 2);
  text(">", 219, 60, c, 2);
  show();
}

void rowIcon(int id, int cx, int cy, uint16_t c) {
  // no backing box: just the strokes themselves, straight lines and tiny dots, same spirit as the now-playing note
  switch (id) {
    case 0: {   // recorder: sound wave bars
      const int h[] = {3, 7, 5, 8, 4};
      for (int k = 0; k < 5; k++) cv.fillRect(cx - 6 + k * 3, cy - h[k] / 2, 2, h[k], c);
      break;
    }
    case 1:   // notepad: three lines, no body
      cv.fillRect(cx - 5, cy - 4, 10, 2, c);
      cv.fillRect(cx - 5, cy - 1, 7, 2, c);
      cv.fillRect(cx - 5, cy + 2, 9, 2, c);
      break;
    case 2:   // music note, same as the now-playing one
      cv.fillCircle(cx - 2, cy + 4, 2, c);
      cv.drawFastVLine(cx, cy - 5, 9, c);
      cv.drawFastHLine(cx, cy - 5, 4, c);
      break;
    case 3:   // transfer: an up arrow stacked right above a down arrow
      cv.drawFastHLine(cx, cy - 7, 1, c);
      cv.drawFastHLine(cx - 1, cy - 6, 3, c);
      cv.drawFastHLine(cx - 2, cy - 5, 5, c);
      cv.drawFastVLine(cx, cy - 4, 3, c);
      cv.drawFastVLine(cx, cy + 1, 3, c);
      cv.drawFastHLine(cx - 2, cy + 4, 5, c);
      cv.drawFastHLine(cx - 1, cy + 5, 3, c);
      cv.drawFastHLine(cx, cy + 6, 1, c);
      break;
    case 5:   // weather: a cloud puff
      cv.fillRoundRect(cx - 5, cy, 10, 5, 2, c);
      cv.fillRoundRect(cx - 2, cy - 3, 6, 4, 2, c);
      break;
    case 6:   // little monitor
      cv.fillRect(cx - 5, cy - 4, 10, 7, c);
      cv.fillRect(cx - 2, cy + 4, 4, 2, c);
      break;
    case 7:   // folder
      cv.fillRect(cx - 5, cy - 4, 4, 2, c);
      cv.fillRect(cx - 5, cy - 2, 10, 6, c);
      break;
    case 8:   // picture: double-outlined frame, bolder, + a dot
      cv.drawRect(cx - 5, cy - 5, 10, 8, c);
      cv.drawRect(cx - 4, cy - 4, 8, 6, c);
      cv.fillCircle(cx + 2, cy - 2, 1, c);
      break;
    default:   // settings: equalizer sliders, three tracks with a knob at a different height on each
      cv.drawFastVLine(cx - 4, cy - 6, 12, c);
      cv.fillRect(cx - 5, cy - 3, 3, 2, c);
      cv.drawFastVLine(cx, cy - 6, 12, c);
      cv.fillRect(cx - 1, cy + 2, 3, 2, c);
      cv.drawFastVLine(cx + 4, cy - 6, 12, c);
      cv.fillRect(cx + 3, cy - 1, 3, 2, c);
      break;
  }
}

// a real paradigm change, not another pill variant: this is a reverse-video terminal
// selector now -- unselected rows are bare numbered text on black, nothing boxed at
// all; the active row is a solid full-width bar with inverted (black-on-accent) text,
// sharp corners throughout. This is what a whiptail/dialog-style picker actually looks
// like, and it can't be mistaken for the old "colored card" look at a glance.
// one clean idea, not a pile of borders: inactive rows are just plain text, nothing
// drawn around them at all. The active row is the only thing on screen with any
// weight -- a single soft-glow rounded pill -- so your eye has exactly one place to
// land instead of nine boxes competing for attention.
void homeList(int sel) {
  frame("", UI_PINK, "");
  const char* names[] = {"Recorder", "Notepad", "Music", "Transfer", "Settings", "Weather", "System", "Files", "Photos"};
  static const int order[] = {0, 1, 2, 5, 8, 7, 3, 6, 4};
  int at = 0;
  for (int i = 0; i < 9; i++) if (order[i] == sel) at = i;

  // big again, like before -- 3 tall pills, large centered text -- but now starting
  // well clear of the top bar (it was starting right under the battery/clock before)
  int rows = 3, rowH = 32, boxH = 27, top0 = 26, top = max(0, min(at - rows / 2, 9 - rows));
  for (int i = top, y = top0; i < 9 && i < top + rows; i++, y += rowH) {
    int id = order[i];
    bool on = i == at;
    cv.fillRoundRect(8, y, 224, boxH, 10, shade(UI_PINK, on ? 0.6f : 0.14f));
    cv.drawRoundRect(8, y, 224, boxH, 10, on ? UI_PINK : shade(UI_PINK, 0.5f));
    text(names[id], 120 - (int)strlen(names[id]) * 6, y + boxH / 2 - 7, on ? WHITE : DIM, 2);
  }
  int railX = 234, railY = top0, railH = rows * rowH - 5;
  int thumbH = max(8, railH * rows / 9);
  int thumbY = railY + (railH - thumbH) * top / max(1, 9 - rows);
  cv.fillRect(railX, thumbY, 3, thumbH, UI_PINK);
  show();
}

// BreeOS: voice notes + notepad for M5Stack Cardputer ADV
void setup() {
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis(GPIO_NUM_38);
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  prefs.begin("advos");
  rot = prefs.getInt("rot2", (prefs.getInt("rot", 1) + 3) % 4);
  volume = prefs.getInt("vol", 10);
  bright = prefs.getInt("bri", 30);
  sleepSec = prefs.getInt("slp", 60);
  gain = prefs.getInt("gain", 4);
  accent = constrain(prefs.getInt("theme", 0), 0, THEME_COUNT - 1);
  applyTheme(accent);
  zone = constrain(prefs.getInt("zone", 0), 0, ZONE_COUNT - 1);
  h12 = prefs.getBool("h12", false);
  batPct = prefs.getBool("batpct", false);
  arcMenu = prefs.getBool("arcmenu", true);
  idleSceneSel = constrain(prefs.getInt("idlescene", 1), 0, IDLE_SCENE_COUNT - 1);
  napMin = prefs.getInt("nap", 10);
  ssid = prefs.getString("ssid", "");
  wpass = prefs.getString("wpass", "");
  setenv("TZ", ZONES[zone], 1);
  tzset();
  M5Cardputer.Display.setRotation(rot);
  M5Cardputer.Display.setBrightness(bright);
  ensureSpeaker();   // once, right here, so if there's a pop it's at boot, not on first play
  M5Cardputer.Speaker.setVolume(volume);
  cv.setColorDepth(16);
  cv.createSprite(240, 135);
  cv.setTextWrap(false);
  server.on("/", page);
  server.on("/get", download);
  server.on("/api/list", apiList);
  server.on("/api/dirs", apiDirs);
  server.on("/api/delete", HTTP_POST, apiDelete);
  server.on("/api/move", HTTP_POST, apiMove);
  server.on("/api/save", HTTP_POST, apiSave);
  server.on("/api/mkdir", HTTP_POST, makeFolder);
  server.on("/upload", HTTP_POST, uploadDone, uploadData);
  shuffled = prefs.getBool("shuf", false);
  repeatMode = prefs.getInt("repeat", 0);
  musicQ = xQueueCreate(8, 1);
  musicLock = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(musicTask, "music", 16384, nullptr, 2, nullptr, 1);
  mountSD();
  timeval zero = {0, 0};
  settimeofday(&zero, nullptr);   // throw away any leftover time
  WiFi.persistent(false);
  sntp_set_time_sync_notification_cb(onTimeSync);
  startSync();
}

void loop() {
  // Recorder, Notepad, Music, Weather, Photos, Files, Transfer, System, Settings
  static const int order[] = {0, 1, 2, 5, 8, 7, 3, 6, 4};
  static int pos = 0;
  static bool redraw = true, warned = false;
  static uint32_t drawn = 0;
  if (redraw || millis() - drawn > (atHome ? 100 : 2000)) {
    if (atHome && cardStale && sdOk && !redraw && !mActive) readCard();   // after the first frame is up
    if (atHome) dashboard(); else if (arcMenu) homeList(order[pos]); else home(order[pos]);
    redraw = false;
    drawn = millis();
  }
  if (batLow && !warned) { toast("Low battery: please charge", UI_PINK); redraw = true; }
  warned = batLow;
  for (auto& k : readKeys(false)) {
    redraw = true;
    // closing an app (like Weather) lands back on the menu, not the dashboard --
    // let space resume paused music from there too, not just from the dashboard
    if (k.c == ' ' && !atHome && weatherPausedMusic) { resumeMusicAfterWeather(); continue; }
    if (atHome) {
      if (k.enter || k.left || k.right) atHome = false;
      if (k.c == 'i') homeHelp();
      if (k.c == 'h') sproutDo(1);
      if (k.c == 'f') sproutDo(2);
      if (k.c == 'j') sproutDo(3);
      if (k.c == 'c') sproutDo(4);
      if (k.c == 'p') openPlayer();
      if (k.c == ' ') { if (weatherPausedMusic) resumeMusicAfterWeather(); else if (mActive) mPaused = !mPaused; }
      if (k.c == 'x') { musicStop(); weatherPausedMusic = false; }
      if (k.up) stepVolume(1);
      if (k.down) stepVolume(-1);
      if (k.up || k.down) M5Cardputer.Speaker.setVolume(volume);
      if (k.c == 'r') {
        if (!prefs.isKey("wname")) toast("Set up Weather first", UI_GOLD);
        else {
          pauseMusicForWeather();
          if (connectWifi()) {
            if (!fetchForecast(prefs.getBool("metric", false))) toast("Couldn't update\nHeap: " + String(ESP.getFreeHeap() / 1024) + " KB", UI_PINK);
            wifiOff();
          }
        }
      }
      break;
    }
    if (k.esc) atHome = true;
    if (!arcMenu) {
      if (k.left) pos = (pos + 8) % 9;
      if (k.right) pos = (pos + 1) % 9;
    } else {
      if (k.up || k.left) pos = (pos + 8) % 9;
      if (k.down || k.right) pos = (pos + 1) % 9;
    }
    int openId = -1;
    if (arcMenu && k.c) {
      const char keyOf[] = {'r', 'n', 'm', 't', 's', 'w', 'i', 'f', 'p'};
      for (int a = 0; a < 9; a++) if (keyOf[a] == k.c) { openId = a; break; }
    }
    if (k.enter) openId = order[pos];
    if (openId >= 0) {
      int sel = openId;
      if (sel < 2) library(sel == 1);
      else if (sel == 2) music();
      else if (sel == 3) transfer();
      else if (sel == 4) settings();
      else if (sel == 5) weather();
      else if (sel == 6) systemApp();
      else if (sel == 7) fileManager();
      else photos();
      cardStale = true;
      // leave pos as it was -- coming back from an app should land on the thing you
      // just opened, not reset to the first item in the menu every single time
    }
  }
  if (!timeOk && !syncing && syncTries < 5 && millis() - syncStart > 60000) startSync();
  if (M5Cardputer.BtnA.wasHold()) {   // hold G0 on the home screen to rotate
    rot = (rot + 1) % 4;
    prefs.putInt("rot2", rot);
    M5Cardputer.Display.fillScreen(BLACK);
    M5Cardputer.Display.setRotation(rot);
    redraw = true;
  }
  delay(10);
}