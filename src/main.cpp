#include <Arduino.h>
#include <TFT_eSPI.h>
#include <XPT2046_Bitbang.h>
#include <SD.h>
#include <SPI.h>
#include "track_filter.h"

// ---- audio player (arduino-audio-tools) ----
#include "AudioTools.h"
#include "AudioTools/Disk/AudioSourceSD.h"
#include "AudioTools/AudioCodecs/CodecMP3Helix.h"
#include "AudioTools/Communication/A2DPStream.h"

// ======================= hardware =======================
constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;
constexpr int      TOUCH_MIN_PRESSURE = 400;
constexpr uint32_t TOUCH_INTERVAL_MS  = 20;

constexpr uint8_t  BL_ON  = HIGH;
constexpr uint8_t  BL_OFF = LOW;
constexpr uint8_t  PIN_SD_CS = 5;              // SD on the default VSPI pins (18/19/23/5)

constexpr uint32_t SCREEN_TIMEOUT_MS = 15000;  // backlight off after 15 s of no tap

// ======================= audio config =======================
const char* MUSIC_DIR      = "/music";
const char* MUSIC_EXT      = "mp3";
const char* HEADPHONE_NAME = "WH-1000XM4C";
constexpr float VOLUME_START = 0.3f;

// ======================= colors (monotone) =======================
constexpr uint16_t UI_BG = TFT_WHITE;
constexpr uint16_t UI_FG = TFT_BLACK;

// ======================= list layout =======================
constexpr int LIST_FONT   = 2;
constexpr int LIST_TOP    = 44;
constexpr int ROW_H       = 36;
constexpr int MAX_VISIBLE = 4;
constexpr int SUP_X = 10,  SUP_Y = 194, SUP_W = 145, SUP_H = 40;   // scroll up
constexpr int SDN_X = 165, SDN_Y = 194, SDN_W = 145, SDN_H = 40;   // scroll down

// ======================= now-playing layout =======================
constexpr int BACK_X = 10,  BACK_Y = 10,  BACK_W = 70,  BACK_H = 34;
constexpr int SCR_X  = 240, SCR_Y  = 10,  SCR_W  = 70,  SCR_H  = 34;   // screen off
constexpr int TITLE_Y  = 52;
constexpr int ARTIST_Y = 78;
constexpr int PB_X   = 10,  PB_Y   = 100, PB_W   = 300, PB_H   = 14;   // progress bar (display only)
constexpr int PREV_X = 20,  PREV_Y = 124, PREV_W = 80,  PREV_H = 42;
constexpr int PLAY_X = 120, PLAY_Y = 124, PLAY_W = 80,  PLAY_H = 42;
constexpr int NEXT_X = 220, NEXT_Y = 124, NEXT_W = 80,  NEXT_H = 42;
constexpr int VDN_X  = 20,  VDN_Y  = 178, VDN_W  = 70,  VDN_H  = 40;
constexpr int SHUF_X = 100, SHUF_Y = 178, SHUF_W = 120, SHUF_H = 40;
constexpr int VUP_X  = 230, VUP_Y  = 178, VUP_W  = 70,  VUP_H  = 40;

// ======================= track data =======================
constexpr size_t MAX_TRACKS = 64;
constexpr size_t NAME_LEN   = 64;
static char trackNames[MAX_TRACKS][NAME_LEN];
static size_t trackCount = 0;

// ======================= application state =======================
enum class Screen { List, NowPlaying };
Screen screen = Screen::List;
int   selected     = -1;
int   scrollOffset = 0;
bool  playing      = false;
bool  shuffle      = false;
bool  needsRedraw  = true;
bool  screenOn     = true;
float volume       = VOLUME_START;

size_t bytesPlayed = 0;        // progress (display only)
long   trackBytes  = 0;
uint32_t lastProgressMs = 0;
uint32_t lastActivityMs = 0;   // time of the last real tap (for the screen timeout)

volatile char currentArtist[48] = "";

// ======================= objects =======================
TFT_eSPI tft = TFT_eSPI();
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);
bool touchWasDown = false;
uint32_t lastTouchMs = 0;

AudioSourceSD   audioSource(MUSIC_DIR, MUSIC_EXT, PIN_SD_CS);
MP3DecoderHelix audioDecoder;
A2DPStream      a2dpOut;
AudioPlayer     audioPlayer(audioSource, a2dpOut, audioDecoder);

// ======================= helpers =======================
bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

void copyName(char* dst, size_t dstSize, const char* src) {
  strncpy(dst, src, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

void shortenForDisplay(char* out, size_t outSize, const char* name, int maxPx, int font) {
  copyName(out, outSize, name);
  size_t len = strlen(out);
  while (len > 4 && tft.textWidth(out, font) > maxPx) {
    len--;
    out[len] = '\0';
    out[len - 1] = out[len - 2] = out[len - 3] = '.';
  }
}

int visibleRows() {
  int remaining = (int)trackCount - scrollOffset;
  if (remaining < 0) remaining = 0;
  return remaining < MAX_VISIBLE ? remaining : MAX_VISIBLE;
}

long fileSizeOf(int idx) {
  char path[NAME_LEN + 8];
  snprintf(path, sizeof(path), "/music/%s", trackNames[idx]);
  File f = SD.open(path);
  long s = f ? (long)f.size() : 0;
  if (f) f.close();
  return s;
}

void drawButton(int x, int y, int w, int h, const char* label) {
  tft.drawRect(x, y, w, h, UI_FG);
  tft.setTextColor(UI_FG, UI_BG);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(label, x + w / 2, y + h / 2, 2);
}

// a button that fills (inverts) when active — used for the shuffle toggle
void drawToggle(int x, int y, int w, int h, const char* label, bool active) {
  if (active) {
    tft.fillRect(x, y, w, h, UI_FG);
    tft.setTextColor(UI_BG, UI_FG);
  } else {
    tft.drawRect(x, y, w, h, UI_FG);
    tft.setTextColor(UI_FG, UI_BG);
  }
  tft.setTextDatum(MC_DATUM);
  tft.drawString(label, x + w / 2, y + h / 2, 2);
}

// small MONOCHROME clownfish, facing left
void drawClownfish(int x, int y) {
  tft.fillTriangle(x + 32, y + 14, x + 46, y + 2, x + 46, y + 26, UI_FG);
  tft.fillRoundRect(x, y + 4, 34, 20, 6, UI_FG);
  tft.fillRect(x + 12, y + 4, 4, 20, UI_BG);
  tft.fillRect(x + 22, y + 4, 4, 20, UI_BG);
  tft.fillCircle(x + 6, y + 12, 2, UI_BG);
}

// ======================= backlight / screen =======================
void screenOff() {
  digitalWrite(TFT_BL, BL_OFF);
  screenOn = false;
}
void screenWake() {
  digitalWrite(TFT_BL, BL_ON);
  screenOn = true;
  needsRedraw = true;
  // NOTE: lastActivityMs is set by the caller using the loop's `now`, never a fresh
  // millis() here — a later millis() would make `now - lastActivityMs` underflow and
  // trip the timeout immediately.
}

// ======================= drawing =======================
void drawList() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString("Music", 10, 8, 4);

  if (trackCount > (size_t)MAX_VISIBLE) {
    char range[24];
    snprintf(range, sizeof(range), "%d-%d/%u",
             scrollOffset + 1, scrollOffset + visibleRows(), (unsigned)trackCount);
    tft.drawString(range, 232, 14, 2);
  }

  if (trackCount == 0) {
    tft.drawString("No tracks", 10, LIST_TOP, LIST_FONT);
    return;
  }

  int rows = visibleRows();
  for (int i = 0; i < rows; i++) {
    int idx = scrollOffset + i;
    int top = LIST_TOP + i * ROW_H;
    if (idx == selected) {
      tft.fillRect(0, top, tft.width(), ROW_H, UI_FG);
      tft.setTextColor(UI_BG, UI_FG);
    } else {
      tft.setTextColor(UI_FG, UI_BG);
    }
    char shown[NAME_LEN];
    shortenForDisplay(shown, sizeof(shown), trackNames[idx], 300, LIST_FONT);
    tft.drawString(shown, 10, top + 9, LIST_FONT);
    tft.drawFastHLine(0, top + ROW_H - 1, tft.width(), UI_FG);
  }

  if (trackCount > (size_t)MAX_VISIBLE) {
    drawButton(SUP_X, SUP_Y, SUP_W, SUP_H, "Up");
    drawButton(SDN_X, SDN_Y, SDN_W, SDN_H, "Down");
  }
}

void drawProgressBar() {
  float frac = (trackBytes > 0) ? (float)bytesPlayed / (float)trackBytes : 0.0f;
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  tft.fillRect(PB_X, PB_Y, PB_W, PB_H, UI_BG);
  tft.drawRect(PB_X, PB_Y, PB_W, PB_H, UI_FG);
  int w = (int)((PB_W - 2) * frac);
  if (w > 0) tft.fillRect(PB_X + 1, PB_Y + 1, w, PB_H - 2, UI_FG);
}

void drawArtistLine() {
  tft.fillRect(10, ARTIST_Y, 300, 18, UI_BG);
  if (currentArtist[0] != '\0') {
    char art[48];
    shortenForDisplay(art, sizeof(art), (const char*)currentArtist, 300, 2);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(UI_FG, UI_BG);
    tft.drawString(art, 10, ARTIST_Y, 2);
  }
}

void drawNowPlaying() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);

  char shown[NAME_LEN];
  shortenForDisplay(shown, sizeof(shown), trackNames[selected], 250, 2);
  tft.drawString(shown, 10, TITLE_Y, 2);

  drawClownfish(268, 48);
  drawArtistLine();
  drawProgressBar();

  drawButton(BACK_X, BACK_Y, BACK_W, BACK_H, "Back");
  drawButton(SCR_X,  SCR_Y,  SCR_W,  SCR_H,  "Screen");
  drawButton(PREV_X, PREV_Y, PREV_W, PREV_H, "Prev");
  drawButton(PLAY_X, PLAY_Y, PLAY_W, PLAY_H, playing ? "Pause" : "Play");
  drawButton(NEXT_X, NEXT_Y, NEXT_W, NEXT_H, "Next");
  drawButton(VDN_X,  VDN_Y,  VDN_W,  VDN_H,  "Vol-");
  drawToggle(SHUF_X, SHUF_Y, SHUF_W, SHUF_H, "Shuffle", shuffle);
  drawButton(VUP_X,  VUP_Y,  VUP_W,  VUP_H,  "Vol+");

  char vol[16];
  snprintf(vol, sizeof(vol), "%d%%", (int)(volume * 100 + 0.5f));
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString(vol, 160, 27, 2);
}

void draw() {
  tft.fillScreen(UI_BG);
  switch (screen) {
    case Screen::List:       drawList();       break;
    case Screen::NowPlaying: drawNowPlaying(); break;
  }
}

// ======================= playback control =======================
void startTrack(int idx) {
  if (idx < 0 || idx >= (int)trackCount) return;
  selected = idx;
  currentArtist[0] = '\0';
  bytesPlayed = 0;
  trackBytes  = fileSizeOf(idx);

  char path[NAME_LEN + 8];
  snprintf(path, sizeof(path), "/music/%s", trackNames[idx]);
  audioPlayer.end();                       // player-managed teardown (frees the decoder, no leak)
  audioPlayer.setPath(path);               // select the new track by exact path
  audioPlayer.setActive(true);
  playing = true;
  screen = Screen::NowPlaying;
  needsRedraw = true;
  Serial.printf("[heap] after start: free=%u max=%u\n",
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

int nextIndex() {
  if (shuffle && trackCount > 1) {
    int idx;
    do { idx = (int)random((long)trackCount); } while (idx == selected);
    return idx;
  }
  int idx = selected + 1;
  if (idx >= (int)trackCount) idx = 0;
  return idx;
}

// ======================= ID3 metadata (best effort, no redraws) =======================
void onMeta(MetaDataType type, const char* str, int len) {
  if (type == Artist) {
    copyName((char*)currentArtist, sizeof(currentArtist), str);
  }
}

// ======================= input / state machine =======================
void handleTap(int x, int y) {
  switch (screen) {
    case Screen::List:
      if (trackCount > (size_t)MAX_VISIBLE) {
        if (inRect(x, y, SUP_X, SUP_Y, SUP_W, SUP_H)) {
          scrollOffset -= MAX_VISIBLE;
          if (scrollOffset < 0) scrollOffset = 0;
          needsRedraw = true;
          return;
        }
        if (inRect(x, y, SDN_X, SDN_Y, SDN_W, SDN_H)) {
          int maxOffset = (int)trackCount - MAX_VISIBLE;
          scrollOffset += MAX_VISIBLE;
          if (scrollOffset > maxOffset) scrollOffset = maxOffset;
          needsRedraw = true;
          return;
        }
      }
      if (y >= LIST_TOP && trackCount > 0) {
        int row = (y - LIST_TOP) / ROW_H;
        if (row >= 0 && row < visibleRows()) {
          int idx = scrollOffset + row;
          if (idx == selected) {
            screen = Screen::NowPlaying;   // already playing this one: just open it, don't restart
            needsRedraw = true;
          } else {
            startTrack(idx);
          }
        }
      }
      break;

    case Screen::NowPlaying:
      if (inRect(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) {
        screen = Screen::List;
        needsRedraw = true;
      } else if (inRect(x, y, SCR_X, SCR_Y, SCR_W, SCR_H)) {
        screenOff();                        // turn the backlight off; playback continues
      } else if (inRect(x, y, PLAY_X, PLAY_Y, PLAY_W, PLAY_H)) {
        playing = !playing;                 // pause by not feeding the decoder (loop gates copy())
        needsRedraw = true;
      } else if (inRect(x, y, PREV_X, PREV_Y, PREV_W, PREV_H)) {
        int idx = selected - 1;
        if (idx < 0) idx = (int)trackCount - 1;
        startTrack(idx);
      } else if (inRect(x, y, NEXT_X, NEXT_Y, NEXT_W, NEXT_H)) {
        startTrack(nextIndex());            // random when shuffle is on
      } else if (inRect(x, y, SHUF_X, SHUF_Y, SHUF_W, SHUF_H)) {
        shuffle = !shuffle;
        needsRedraw = true;
      } else if (inRect(x, y, VDN_X, VDN_Y, VDN_W, VDN_H)) {
        volume -= 0.1f;
        if (volume < 0.0f) volume = 0.0f;
        audioPlayer.setVolume(volume);
        needsRedraw = true;
      } else if (inRect(x, y, VUP_X, VUP_Y, VUP_W, VUP_H)) {
        volume += 0.1f;
        if (volume > 1.0f) volume = 1.0f;
        audioPlayer.setVolume(volume);
        needsRedraw = true;
      }
      break;
  }
}

// ======================= SD scan for the track list =======================
const char dot = '.';

void scanMusic() {
  trackCount = 0;
  File dir = SD.open("/music");
  if (!dir || !dir.isDirectory()) {
    Serial.println("no /music folder");
    return;
  }
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char* name = f.name();
    if (f.isDirectory())          continue;
    if (name[0] == dot)           continue;
    if (!hasMp3Extension(name))   continue;
    if (strlen(name) >= NAME_LEN) continue;
    if (trackCount == MAX_TRACKS) break;
    strcpy(trackNames[trackCount], name);
    trackCount++;
  }
  dir.close();
  Serial.printf("found %u tracks\n", (unsigned)trackCount);
}

// ======================= setup / loop =======================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[player] boot");

  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, BL_ON);
  randomSeed(micros());

  if (SD.begin(PIN_SD_CS)) {
    Serial.printf("[player] SD ok, type=%d\n", SD.cardType());
  } else {
    Serial.println("[player] SD mount FAILED");
  }
  scanMusic();

  tft.init();
  tft.setRotation(1);
  touch.begin();

  auto cfg = a2dpOut.defaultConfig(TX_MODE);
  cfg.name                = HEADPHONE_NAME;
  cfg.auto_reconnect      = true;
  cfg.silence_on_nodata   = true;
  cfg.wait_for_connection = false;
  a2dpOut.begin(cfg);

  audioSource.setMetadataCallback(onMeta, SELECT_ID3);
  audioPlayer.setVolume(volume);
  audioPlayer.setAutoNext(false);
  audioPlayer.begin(0, false);

  lastActivityMs = millis();
  Serial.println("[player] ready");
}

void loop() {
  size_t n = playing ? audioPlayer.copy() : 0;   // paused = stop feeding; decoder stays allocated
  bytesPlayed += n;

  uint32_t now = millis();
  if (now - lastTouchMs >= TOUCH_INTERVAL_MS) {
    lastTouchMs = now;
    TouchPoint p = touch.getTouch();
    bool touchIsDown = p.zRaw > TOUCH_MIN_PRESSURE;
    if (touchIsDown && !touchWasDown) {            // tap edge
      lastActivityMs = now;                        // reset the timeout using the loop's `now`
      if (!screenOn) {
        screenWake();                              // first tap only wakes the screen
      } else {
        handleTap(p.x, p.y);
      }
    }
    touchWasDown = touchIsDown;
  }

  // auto screen-off after inactivity (playback keeps running)
  if (screenOn && now - lastActivityMs > SCREEN_TIMEOUT_MS) {
    screenOff();
  }

  if (screenOn) {
    if (screen == Screen::NowPlaying && !needsRedraw && now - lastProgressMs > 1000) {
      lastProgressMs = now;
      drawProgressBar();
      drawArtistLine();
    }
    if (needsRedraw) {
      needsRedraw = false;
      draw();
    }
  }
}