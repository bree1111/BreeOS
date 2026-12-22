// BreeOS: voice notes + notepad for M5Stack Cardputer ADV
#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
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

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

M5Canvas cv(&M5Cardputer.Display);
Preferences prefs;
bool sdOk = false;
int rot = 1, volume = 180;

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
const uint16_t BG = rgb(14, 14, 28), CARD = rgb(34, 34, 62), DIM = rgb(140, 140, 175),
               UI_PINK = rgb(255, 80, 140), CYAN_ = rgb(60, 210, 240), LIME = rgb(130, 230, 110), UI_GOLD = rgb(255, 195, 70);

int bright = 130, sleepSec = 60, gain = 4, accent = 0, zone = 0;
String ssid, wpass;
bool h12 = false;
const int SLEEPS[] = {0, 30, 60, 120, 300};
const char* ZONES[] = {"PST8PDT,M3.2.0,M11.1.0", "MST7MDT,M3.2.0,M11.1.0", "CST6CDT,M3.2.0,M11.1.0", "EST5EDT,M3.2.0,M11.1.0", "UTC0"};
const char* ZNAMES[] = {"Pacific", "Mountain", "Central", "Eastern", "UTC"};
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
void pollSync() {
  if (!syncing) return;
  if (!ntpStarted && WiFi.status() == WL_CONNECTED) {
    configTzTime(ZONES[zone], "pool.ntp.org");
    ntpStarted = true;
  }
  if (clockSet() || millis() - syncStart > 30000) {
    syncing = false;
    WiFi.mode(WIFI_OFF);
  }
}

// ---------- input ----------
struct Key { char c = 0; bool enter = false, del = false, esc = false, up = false, down = false, left = false, right = false; bool tab = false; };

std::vector<Key> readKeys(bool typing) {
  static std::vector<char> prev;
  static bool pe, pd, pt;
  std::vector<Key> out;
  M5Cardputer.update();
  pollSync();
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
void frame(const String& title, uint16_t accent, const char* hint) {
  cv.fillSprite(BG);
  cv.drawRoundRect(0, 0, 240, 135, 8, accent);
  cv.drawRoundRect(1, 1, 238, 133, 7, accent);
  cv.fillRoundRect(5, 5, 230, 17, 5, accent);
  text(title, 11, 10, BG);
  int bat = M5Cardputer.Power.getBatteryLevel();
  text(String(bat) + "%", 205, 10, BG);
  if (clockSet()) {   // right-aligned, two characters clear of the battery
    String t = stamp(h12 ? "%I:%M %p" : "%H:%M");
    if (h12 && t[0] == '0') t.remove(0, 1);
    text(t, 193 - t.length() * 6, 10, BG);
  }
  if (!sdOk) text("NO SD", 104, 10, BG);
  text(hint, max(6, (240 - (int)strlen(hint) * 6) / 2), 123, DIM);
}
void show() { cv.pushSprite(0, 0); }
void toast(const String& msg, uint16_t color = UI_GOLD) {
  cv.fillRoundRect(14, 48, 212, 38, 8, CARD);
  cv.drawRoundRect(14, 48, 212, 38, 8, color);
  text(msg, max(18, 120 - (int)msg.length() * 3), 63, WHITE);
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
  String path = nextName("/rec", "memo", "mp3");
  if (!path.length()) return toast("Memo folder is full", UI_PINK);
  shine_config_t c;
  shine_set_config_mpeg_defaults(&c.mpeg);
  c.wave.channels = PCM_MONO;
  c.wave.samplerate = RATE;
  c.mpeg.mode = MONO;
  c.mpeg.bitr = 64;
  shine_t enc = shine_initialise(&c);
  if (!enc) return toast("Out of memory", UI_PINK);
  File f = SD.open(path, FILE_WRITE);
  if (!f) { shine_close(enc); return toast("Can't write to SD", UI_PINK); }

  M5Cardputer.Speaker.end();
  if (!M5Cardputer.Mic.begin()) {
    f.close(); shine_close(enc); M5Cardputer.Speaker.begin();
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
    }
    if (millis() - drawn > 100) {
      drawn = millis();
      wave[h] = min(40, peak / 300 + 2);
      h = (h + 1) % 36;
      peak = 0;
      uint32_t s = (uint64_t)frames * FRAME / RATE;
      char t[8];
      snprintf(t, sizeof(t), "%02lu:%02lu", s / 60, s % 60);
      frame(paused ? "Paused" : "Recording", UI_PINK, "Space pause     Enter save");
      if ((millis() / 500) % 2) cv.fillCircle(52, 45, 6, UI_PINK);
      text(t, 75, 35, WHITE, 3);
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
  M5Cardputer.Speaker.begin();
  M5Cardputer.Speaker.setVolume(volume);
  toast(bad ? "SD write failed" : "Memo saved", bad ? UI_PINK : LIME);
}

// ---------- play ----------
class Out : public AudioOutput {
  int16_t buf[3][1536];
  int n = 0, i = 0;
 public:
  bool begin() override { n = 0; return true; }
  bool ConsumeSample(int16_t s[2]) override {
    if (n >= 1536) { flush(); return false; }   // the decoder offers this sample again
    int16_t c[2] = {s[0], s[1]};
    MakeSampleStereo16(c);
    buf[i][n++] = ((int32_t)c[0] + c[1]) / 2;
    return true;
  }
  void flush() override {
    if (n) M5Cardputer.Speaker.playRaw(buf[i], n, hertz, false, 1, 0);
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
  frame(paused ? "Paused" : "Now playing", a, "Space pause  , / skip  ` stop");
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
  int v = volume * 60 / 255;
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
  auto* src = new AudioFileSourceSD(it.path.c_str());
  auto* out = new Out();
  auto* mp3 = new AudioGeneratorMP3();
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
        if (k.up) volume = min(255, volume + 15);
        if (k.down) volume = max(0, volume - 15);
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
    if (unsaved && millis() - saved > 10000) save();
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
      frame("Writing", UI_GOLD, "` save  Tab time  Fn+,/ move");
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
      frame(notes ? "Notepad" : "Voice memos", accent, "Enter open  R rename  Del  ` back");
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

bool connectWifi() {
  if (!ssid.length()) { toast("Set Wi-Fi in Settings", UI_PINK); return false; }
  syncing = false;
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), wpass.c_str());
  frame("Wi-Fi", CYAN_, "` cancel");
  text("Connecting...", 81, 62, WHITE);
  show();
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    for (auto& k : readKeys(false)) if (k.esc) start = millis() - 15000;
    delay(20);
  }
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.mode(WIFI_OFF);
    toast("Couldn't connect", UI_PINK);
    return false;
  }
  configTzTime(ZONES[zone], "pool.ntp.org");
  for (int i = 0; i < 50 && !clockSet(); i++) delay(100);
  return true;
}
bool allowed() {
  if (server.authenticate("bree", pin.c_str())) return true;
  server.requestAuthentication();
  return false;
}
void page() {
  if (!allowed()) return;
  String h = "<meta name=viewport content='width=device-width'><body style='font-family:sans-serif;background:#0e0e1c;color:#fff'><h1>BreeOS</h1>";
  for (const char* dir : {"/rec", "/notes"}) {
    h += String("<h3>") + dir + "</h3>";
    for (auto& it : scan(dir, false)) {
      String n = it.path.substring(it.path.lastIndexOf('/') + 1), u = it.path;
      u.replace(" ", "%20");
      h += "<p><a style='color:#3cd2f0' href=\"/get?f=" + u + "\">" + n + "</a></p>";
    }
  }
  server.send(200, "text/html", h);
}
void download() {
  if (!allowed()) return;
  String path = server.arg("f");
  if ((!path.startsWith("/rec/") && !path.startsWith("/notes/")) || path.indexOf("..") >= 0) return server.send(403);
  File f = SD.open(path);
  if (!f) return server.send(404);
  server.sendHeader("Content-Disposition", "attachment; filename=\"" + path.substring(path.lastIndexOf('/') + 1) + "\"");
  server.streamFile(f, "application/octet-stream");
  f.close();
}
void transfer() {
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  if (!connectWifi()) return;
  pin = String(100000 + esp_random() % 900000);
  server.begin();
  frame("File transfer", LIME, "` stop");
  text("On the same Wi-Fi, open:", 12, 32, DIM);
  text("http://" + WiFi.localIP().toString(), 12, 46, WHITE);
  text("User:  bree", 12, 70, WHITE);
  text("Code:", 12, 90, DIM);
  text(pin, 60, 86, UI_GOLD, 2);
  show();
  bool quit = false;
  while (!quit) {
    server.handleClient();
    for (auto& k : readKeys(false)) if (k.esc) quit = true;
    delay(5);
  }
  server.stop();
  WiFi.mode(WIFI_OFF);
}

// ---------- settings ----------
const uint16_t ACCENTS[] = {CYAN_, UI_PINK, LIME, UI_GOLD};
const char* ANAMES[] = {"Cyan", "Pink", "Lime", "Gold"};

void settings() {
  int sel = 0;
  while (true) {
    String rows[] = {
      "Brightness   " + String(bright),
      "Screen off   " + (sleepSec ? String(sleepSec) + " s" : String("never")),
      "Volume       " + String(volume),
      "Mic boost    " + String(gain) + "x",
      String("Color        ") + ANAMES[accent],
      String("Time zone    ") + ZNAMES[zone],
      String("Clock        ") + (h12 ? "12h" : "24h"),
      "Wi-Fi name   " + ssid.substring(0, 20),
      "Wi-Fi pass   " + String(wpass.length() ? "******" : ""),
      "Sync clock now",
      "Reset settings"};
    frame("Settings", ACCENTS[accent], ", / change  Enter edit  ` back");
    int top = sel > 9 ? 1 : 0;   // scroll to reach the last row
    for (int i = 0; i < 10; i++) {
      if (i + top == sel) cv.fillRoundRect(8, 26 + i * 9, 224, 10, 3, ACCENTS[accent]);
      text(rows[i + top], 14, 27 + i * 9, i + top == sel ? BG : WHITE);
    }
    show();
    for (auto& k : readKeys(false)) {
      int d = k.right - k.left;
      if (k.esc) {
        prefs.putInt("bri", bright); prefs.putInt("slp", sleepSec); prefs.putInt("vol", volume);
        prefs.putInt("gain", gain); prefs.putInt("acc", accent); prefs.putInt("zone", zone);
        prefs.putBool("h12", h12); prefs.putString("ssid", ssid); prefs.putString("wpass", wpass);
        setenv("TZ", ZONES[zone], 1);
        tzset();
        return;
      }
      if (k.up) sel = (sel + 10) % 11;
      if (k.down) sel = (sel + 1) % 11;
      if (d && sel == 0) M5Cardputer.Display.setBrightness(bright = constrain(bright + d * 25, 30, 255));
      if (d && sel == 1) {
        int i = 0;
        while (i < 4 && SLEEPS[i] != sleepSec) i++;
        sleepSec = SLEEPS[(i + d + 5) % 5];
      }
      if (d && sel == 2) M5Cardputer.Speaker.setVolume(volume = constrain(volume + d * 15, 0, 255));
      if (d && sel == 3) gain = constrain(gain + d, 1, 8);
      if (d && sel == 4) accent = (accent + d + 4) % 4;
      if (d && sel == 5) zone = (zone + d + 5) % 5;
      if (d && sel == 6) h12 = !h12;
      if (k.enter && sel == 10 && confirmDelete("Reset all settings?")) {
        prefs.clear();
        WiFi.persistent(true);
        WiFi.mode(WIFI_STA);
        WiFi.disconnect(true, true);   // also erase the Wi-Fi system's saved copy
        delay(200);
        ESP.restart();
      }
      if (k.enter && sel == 7) prompt("Wi-Fi name", ssid, 32);
      if (k.enter && sel == 8) prompt("Wi-Fi password", wpass, 63);
      if (k.enter && sel == 9 && connectWifi()) {
        toast(clockSet() ? "Clock set" : "No time received", clockSet() ? LIME : UI_PINK);
        WiFi.mode(WIFI_OFF);
      }
    }
    delay(10);
  }
}

// ---------- home ----------
// ---------- music ----------
bool shuffled = false;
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
void drawRecord(const String& path, float progress, bool paused, float angle, int num, int total) {
  uint16_t a = rgb(180, 130, 255);
  frame(paused ? "Paused" : "Music", a, ",/ track  [] seek  s mix  ` stop");
  cv.fillCircle(50, 66, 36, BLACK);
  for (int r = 32; r > 16; r -= 5) cv.drawCircle(50, 66, r, CARD);
  cv.fillCircle(50, 66, 13, a);
  cv.fillCircle(50, 66, 2, BG);
  cv.fillCircle(50 + (int)(cosf(angle) * 25), 66 + (int)(sinf(angle) * 25), 3, WHITE);
  String title = baseName(path);
  title = title.substring(0, title.lastIndexOf('.'));
  for (int i = 0; i < 3 && i * 22 < (int)title.length(); i++)
    text(title.substring(i * 22, i * 22 + 22), 96, 30 + i * 11, WHITE);
  String album = baseName(path.substring(0, path.lastIndexOf('/')));
  text(album.substring(0, 22), 96, 67, DIM);
  text(String(num) + " of " + String(total), 96, 84, a);
  if (shuffled) text("SHUFFLE", 182, 84, LIME);
  cv.fillRoundRect(14, 108, 212, 6, 3, CARD);
  cv.fillRoundRect(14, 108, max(6, (int)(212 * progress)), 6, 3, a);
  show();
}
// returns 1 = next, -1 = previous, 0 = stop, 2 = couldn't play
int playTrack(const std::vector<String>& list, std::vector<int>& order, int& pos) {
  String path = list[order[pos]], l = lower(path);
  auto* src = new AudioFileSourceSD(path.c_str());
  auto* out = new Out();
  bool mp3 = l.endsWith(".mp3"), wav = l.endsWith(".wav");
  AudioGenerator* gen;
  if (mp3) gen = new AudioGeneratorMP3();
  else if (wav) gen = new AudioGeneratorWAV();
  else if (l.endsWith(".flac")) gen = new AudioGeneratorFLAC();
  else gen = new AudioGeneratorAAC();
  if (mp3) {   // jump over the ID3 tag, which can hold large cover art
    uint8_t h[10];
    if (src->read(h, 10) == 10 && !memcmp(h, "ID3", 3))
      src->seek(10 + ((h[6] << 21) | (h[7] << 14) | (h[8] << 7) | h[9]), SEEK_SET);
    else src->seek(0, SEEK_SET);
  }
  int result = 1;
  if (src->isOpen() && gen->begin(src, out)) {
    bool paused = false, done = false;
    uint32_t drawn = 0;
    float angle = 0;
    while (!done && gen->isRunning()) {
      for (auto& k : readKeys(false)) {
        drawn = 0;
        if (k.enter || k.esc || k.del) { result = 0; done = true; }
        if (k.right) { result = 1; done = true; }
        if (k.left) { result = -1; done = true; }
        if (k.c == ' ') paused = !paused;
        if (k.c == 's') {
          shuffled = !shuffled;
          prefs.putBool("shuf", shuffled);
          order = makeOrder(list.size(), order[pos], pos);
        }
        if ((k.c == '[' || k.c == ']') && (mp3 || wav)) {
          long step = wav ? 882000 : 160000;   // roughly 5-10 seconds
          long to = (long)src->getPos() + (k.c == ']' ? step : -step);
          src->seek(constrain(to, wav ? 44L : 0L, (long)src->getSize() - 1), SEEK_SET);
        }
        if (k.up) volume = min(255, volume + 15);
        if (k.down) volume = max(0, volume - 15);
        M5Cardputer.Speaker.setVolume(volume);
      }
      if (done) break;
      if (paused) delay(10);
      else if (!gen->loop()) break;
      if (millis() - drawn > 150) {
        drawn = millis();
        if (!paused) angle += 0.5f;
        float p = src->getSize() ? (float)src->getPos() / src->getSize() : 0;
        drawRecord(path, p, paused, angle, pos + 1, list.size());
      }
    }
    if (done) M5Cardputer.Speaker.stop();
    gen->stop();
    while (!done && M5Cardputer.Speaker.isPlaying()) delay(5);
    M5Cardputer.Speaker.stop();
  } else {
    result = 2;
    toast("Can't play this one", UI_PINK);
  }
  delete gen; delete out; delete src;
  return result;
}
void playQueue(const std::vector<String>& list, int first) {
  if (list.empty()) return toast("No music here", UI_PINK);
  int pos, failed = 0;
  auto order = makeOrder(list.size(), first, pos);
  while (pos >= 0 && pos < (int)order.size()) {
    int r = playTrack(list, order, pos);
    if (r == 0) break;
    if (r == 2) { if (++failed >= 3) break; r = 1; }
    else failed = 0;
    pos = max(0, pos + r);
  }
  prefs.putInt("vol", volume);
}
void music() {
  if (!sdOk && !mountSD()) return toast("SD card not detected", UI_PINK);
  String dir = "/music";
  std::vector<String> dirs, files;
  readDir(dir, dirs, files);
  int sel = 0;
  uint32_t drawn = 0;
  while (true) {
    int total = 1 + dirs.size() + files.size(), nd = dirs.size();
    if (millis() - drawn > 3000) {
      drawn = millis();
      frame(dir == "/music" ? String("Music") : baseName(dir).substring(0, 14), rgb(180, 130, 255),
            shuffled ? "s shuffle: ON     ` back" : "s shuffle: off    ` back");
      for (int i = max(0, sel - 4), y = 27; i < total && y < 115; i++, y += 19) {
        String label = i == 0 ? String("> Play all") : i <= nd ? "[" + baseName(dirs[i - 1]) + "]" : baseName(files[i - 1 - nd]);
        cv.fillRoundRect(8, y, 224, 17, 5, i == sel ? rgb(180, 130, 255) : CARD);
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
      if (k.enter) {
        if (sel == 0) {
          std::vector<String> all;
          gather(dir, all);
          playQueue(all, shuffled && all.size() ? esp_random() % all.size() : 0);
        } else if (sel <= nd) { dir = dirs[sel - 1]; moved = true; }
        else playQueue(files, sel - 1 - nd);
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

void home(int sel) {
  frame("BreeOS", ACCENTS[accent], ", left    Enter open    right /");
  const char* names[] = {"Voice", "Notepad", "Music", "Transfer", "Settings"};
  const uint16_t cols[] = {UI_PINK, UI_GOLD, rgb(180, 130, 255), LIME, CYAN_};
  uint16_t c = cols[sel];
  cv.fillRoundRect(30, 26, 180, 83, 12, c);
  if (sel == 0) {            // microphone
    cv.fillRoundRect(111, 33, 18, 30, 9, BG);
    cv.fillRect(118, 64, 4, 9, BG);
    cv.fillRect(108, 73, 24, 4, BG);
  } else if (sel == 1) {     // notepad
    cv.fillRoundRect(103, 32, 34, 46, 5, BG);
    for (int y = 41; y <= 65; y += 8) cv.fillRect(109, y, 22, 3, c);
  } else if (sel == 2) {     // music note
    cv.fillCircle(106, 72, 9, BG);
    cv.fillCircle(132, 66, 9, BG);
    cv.fillRect(111, 40, 5, 32, BG);
    cv.fillRect(137, 34, 5, 32, BG);
    cv.fillTriangle(111, 40, 141, 34, 141, 43, BG);
    cv.fillTriangle(111, 40, 111, 49, 141, 43, BG);
  } else if (sel == 3) {     // up and down arrows
    cv.fillTriangle(96, 50, 108, 34, 120, 50, BG);
    cv.fillRect(104, 50, 8, 26, BG);
    cv.fillTriangle(120, 62, 132, 78, 144, 62, BG);
    cv.fillRect(128, 36, 8, 26, BG);
  } else {                   // sliders
    for (int k = 0; k < 3; k++) {
      int y = 40 + k * 15;
      cv.fillRoundRect(94, y - 2, 52, 4, 2, BG);
      cv.fillCircle(k == 1 ? 133 : 107 + k * 3, y, 6, BG);
    }
  }
  text(names[sel], 120 - strlen(names[sel]) * 6, 87, BG, 2);
  text("<", 11, 60, c, 2);
  text(">", 219, 60, c, 2);
  for (int k = 0; k < 5; k++) cv.fillCircle(96 + k * 12, 115, k == sel ? 3 : 2, k == sel ? c : DIM);
  show();
}

void setup() {
  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  prefs.begin("advos");
  rot = prefs.getInt("rot2", (prefs.getInt("rot", 1) + 3) % 4);
  volume = prefs.getInt("vol", 180);
  bright = prefs.getInt("bri", 130);
  sleepSec = prefs.getInt("slp", 60);
  gain = prefs.getInt("gain", 4);
  accent = prefs.getInt("acc", 0);
  zone = prefs.getInt("zone", 0);
  h12 = prefs.getBool("h12", false);
  ssid = prefs.getString("ssid", "");
  wpass = prefs.getString("wpass", "");
  setenv("TZ", ZONES[zone], 1);
  tzset();
  M5Cardputer.Display.setRotation(rot);
  M5Cardputer.Display.setBrightness(bright);
  M5Cardputer.Speaker.setVolume(volume);
  cv.setColorDepth(16);
  cv.createSprite(240, 135);
  cv.setTextWrap(false);
  server.on("/", page);
  server.on("/get", download);
  shuffled = prefs.getBool("shuf", false);
  mountSD();
  timeval zero = {0, 0};
  settimeofday(&zero, nullptr);   // throw away any leftover time
  WiFi.persistent(false);
  sntp_set_time_sync_notification_cb(onTimeSync);
  startSync();
}

void loop() {
  static int sel = 0;
  static bool redraw = true;
  static uint32_t drawn = 0;
  if (redraw || millis() - drawn > 2000) { home(sel); redraw = false; drawn = millis(); }
  for (auto& k : readKeys(false)) {
    redraw = true;
    if (k.left) sel = (sel + 4) % 5;
    if (k.right) sel = (sel + 1) % 5;
    if (k.enter) {
      if (sel < 2) library(sel == 1);
      else if (sel == 2) music();
      else if (sel == 3) transfer();
      else settings();
    }
  }
  if (!timeOk && !syncing && syncTries < 5 && millis() - syncStart > 60000) startSync();
  if (M5Cardputer.BtnA.wasPressed()) { rot = (rot + 1) % 4; prefs.putInt("rot2", rot); M5Cardputer.Display.fillScreen(BLACK); M5Cardputer.Display.setRotation(rot); redraw = true; }
  delay(10);
}
