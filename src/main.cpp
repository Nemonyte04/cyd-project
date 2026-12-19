// CYD Bluetooth MP3 player
// Libraries: arduino-audio-tools 1.3.0, arduino-libhelix 0.9.5, ESP32-A2DP 1.8.12, TFT_eSPI, XPT2046_Bitbang
//
// Design notes (verified against the library sources):
//  * The MP3 decoder is allocated ONCE and never freed. AudioPlayer::end()/setPath() normally call
//    decoder end()+begin(), which in libhelix frees and re-mallocs ~30 KB in 8 blocks on every track
//    change. With Bluetooth also using the heap that eventually fails -> abort(). PersistentMP3Decoder
//    turns end()/begin() into a cheap buffer reset after the first allocation.
//  * AudioPlayer::copy() sleeps 100 ms when the A2DP buffer is full (setDelayIfOutputFull). The A2DP
//    buffer only held ~87 ms, so that sleep caused underruns. Disabled; buffer enlarged to ~116 ms.
//  * Nothing is decoded until the headphones are connected. A disconnect pauses playback.
//  * ID3 metadata must be registered on the AudioPlayer (AudioSourceSD's version is a no-op stub).
//  * AudioPlayer::begin() re-enables auto-next from the source, so setAutoNext(false) must come after it.
//    (AudioSourceSD::isAutoNext() is hard-coded to true, so the source's own setAutoNext is ignored.)
//  * A2DPStream creates its buffer with readMaxWait = portMAX_DELAY (A2DPStream.h:25). When the buffer
//    is empty the Bluetooth stack's data callback then BLOCKS instead of returning silence, which
//    stalls the Bluedroid A2DP source task. After a stall it sends a burst to catch up, the stream
//    falls out of step and the next track stutters. The read wait is set to 0, so an empty buffer
//    gives silence (silence_on_nodata) and the BT task never stalls.
//  * A2DPStream::write() waits forever for space by default (tx_write_timeout_ms = -1). After a
//    disconnect nobody drains the buffer, so loop() would hang inside copy(). A timeout bounds it.
//  * End of file is detected from the file itself. AudioPlayer only reports it after
//    timeoutAutoNext (500 ms), long enough to drain the A2DP buffer.
//  * The library ID3v1 parser scans every audio chunk (ID3v2's tag_processed is never set true) and
//    "TAG+" in the audio would memcpy into a null pointer. Only ID3v2 goes through the library;
//    the ID3v1 artist is read directly from the last 128 bytes of the file.

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <XPT2046_Bitbang.h>
#include <SD.h>
#include <SPI.h>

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
constexpr uint8_t  PIN_SD_CS = 5;
constexpr uint32_t SCREEN_TIMEOUT_MS = 15000;

// ======================= audio config =======================
const char* MUSIC_DIR      = "/music";
const char* MUSIC_EXT      = "mp3";
const char* HEADPHONE_NAME = "WH-1000XM4C";
constexpr float VOLUME_START   = 0.3f;
constexpr int   A2DP_BUF_BYTES = 512 * 40;   // 20480 B = ~116 ms of 44.1 kHz stereo (default was 15360)
constexpr int   A2DP_WRITE_TIMEOUT_MS = 300; // connected: a write waits a few ms at most; disconnected: bounded
constexpr int   A2DP_SAMPLE_RATE = 44100;    // A2DPStream/SBC output rate is fixed; there is no resampler

// ======================= colors (monotone) =======================
constexpr uint16_t UI_BG = TFT_WHITE;
constexpr uint16_t UI_FG = TFT_BLACK;

// ======================= list layout =======================
constexpr int LIST_FONT   = 2;
constexpr int LIST_TOP    = 44;
constexpr int ROW_H       = 36;
constexpr int MAX_VISIBLE = 4;
constexpr int SUP_X = 10,  SUP_Y = 194, SUP_W = 145, SUP_H = 40;
constexpr int SDN_X = 165, SDN_Y = 194, SDN_W = 145, SDN_H = 40;

// ======================= now-playing layout =======================
constexpr int BACK_X = 10,  BACK_Y = 10,  BACK_W = 70,  BACK_H = 34;
constexpr int SCR_X  = 240, SCR_Y  = 10,  SCR_W  = 70,  SCR_H  = 34;
constexpr int TITLE_Y  = 52;
constexpr int ARTIST_Y = 78;
constexpr int PB_X   = 10,  PB_Y   = 100, PB_W   = 300, PB_H   = 14;
constexpr int PB_HIT_Y = 94, PB_HIT_H = 28;               // taller touch target for seeking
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
bool  playing      = false;     // user intent: audio flows only when also connected
bool  connected    = false;
// Set from the BT task. ESP32-A2DP starts the media stream only on its 10 s heartbeat after
// connecting; until then nothing reads the A2DP buffer, so decoding would only time out and drop audio.
volatile bool streaming = false;
bool  shuffle      = false;
bool  fullRedraw   = true;
bool  screenOn     = true;
float volume       = VOLUME_START;

uint32_t lastProgressMs = 0;
uint32_t lastActivityMs = 0;
uint32_t lastHeapLogMs  = 0;
bool  touchWasDown = false;
uint32_t lastTouchMs = 0;
int   lastPbFill = -1;           // pixels of progress bar currently filled (-1 = unknown)

char currentArtist[48] = "";
bool artistDirty = false;

// ======================= decoder that never frees its memory =======================
// Exposes libhelix internals needed for a reset without free/malloc.
class ResettableHelix : public libhelix::MP3DecoderHelix {
 public:
  void softReset() {
    frame_buffer.reset();        // drop undecoded bytes of the previous stream
    frame_counter = 0;
    if (decoder != nullptr) {    // drop the bit reservoir of the previous stream
      MP3DecInfo* d = (MP3DecInfo*)decoder;
      d->mainDataBegin = 0;
      d->mainDataBytes = 0;
      d->freeBitrateFlag = 0;    // else a free-format file poisons every later track
      d->freeBitrateSlots = 0;
    }
  }
};

class PersistentMP3Decoder : public MP3DecoderHelix {
 public:
  PersistentMP3Decoder() {
    delete mp3;                  // base ctor created a plain libhelix decoder (no buffers yet)
    helix = new ResettableHelix();
    mp3 = helix;
    if (mp3 != nullptr) mp3->setReference(this);
  }
  using MP3DecoderHelix::begin;
  bool begin() override {
    if (helix == nullptr) return false;
    if (allocated) { helix->softReset(); return true; }
    allocated = MP3DecoderHelix::begin();          // the one and only allocation
    Serial.printf("[mem] decoder alloc %s, free=%u max=%u\n", allocated ? "ok" : "FAILED",
                  ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    return allocated;
  }
  void end() override { if (allocated) helix->softReset(); }   // keep memory
  void reset()        { if (allocated) helix->softReset(); }
 private:
  ResettableHelix* helix = nullptr;
  bool allocated = false;
};

// ======================= objects =======================
TFT_eSPI tft = TFT_eSPI();
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);

AudioSourceSD        audioSource(MUSIC_DIR, MUSIC_EXT, PIN_SD_CS);
PersistentMP3Decoder audioDecoder;
A2DPStream           a2dpOut;
AudioPlayer          audioPlayer(audioSource, a2dpOut, audioDecoder);

// A2DP always sends 44.1 kHz. An MP3 at another rate would play at the wrong speed, so log it.
class RateWatcher : public AudioInfoSupport {
 public:
  void setAudioInfo(AudioInfo info) override {
    if (info.sample_rate != 0 && (int)info.sample_rate != A2DP_SAMPLE_RATE)
      Serial.printf("[warn] MP3 is %d Hz, A2DP plays %d Hz: wrong pitch/speed\n",
                    (int)info.sample_rate, A2DP_SAMPLE_RATE);
  }
  AudioInfo audioInfo() override { return AudioInfo(); }
} rateWatcher;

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
// AudioSourceSD hands the player a pointer to its fs::File member.
File* currentFile() {
  Stream* s = audioPlayer.getStream();
  return s ? static_cast<File*>(s) : nullptr;
}
void drawButton(int x, int y, int w, int h, const char* label) {
  tft.drawRect(x, y, w, h, UI_FG);
  tft.setTextColor(UI_FG, UI_BG);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(label, x + w / 2, y + h / 2, 2);
}
void drawToggle(int x, int y, int w, int h, const char* label, bool active) {
  tft.fillRect(x, y, w, h, active ? UI_FG : UI_BG);
  tft.drawRect(x, y, w, h, UI_FG);
  tft.setTextColor(active ? UI_BG : UI_FG, active ? UI_FG : UI_BG);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(label, x + w / 2, y + h / 2, 2);
}
void drawClownfish(int x, int y) {
  tft.fillTriangle(x + 32, y + 14, x + 46, y + 2, x + 46, y + 26, UI_FG);
  tft.fillRoundRect(x, y + 4, 34, 20, 6, UI_FG);
  tft.fillRect(x + 12, y + 4, 4, 20, UI_BG);
  tft.fillRect(x + 22, y + 4, 4, 20, UI_BG);
  tft.fillCircle(x + 6, y + 12, 2, UI_BG);
}
const char* statusText() {
  if (connected) return "BT connected";
  return playing ? "Waiting for BT..." : "BT searching...";
}

// ======================= backlight =======================
void screenOff() { digitalWrite(TFT_BL, BL_OFF); screenOn = false; }
void screenWake() { digitalWrite(TFT_BL, BL_ON); screenOn = true; fullRedraw = true; }

// ======================= small in-place updates =======================
void updateProgressBar(bool force) {
  File* f = currentFile();
  float frac = 0.0f;
  if (f && selected >= 0 && f->size() > 0) frac = (float)f->position() / (float)f->size();
  if (frac < 0) frac = 0;
  if (frac > 1) frac = 1;
  int fill = (int)((PB_W - 2) * frac);
  if (!force && fill == lastPbFill) return;          // nothing visible changed -> no SPI traffic
  if (force || lastPbFill < 0 || fill < lastPbFill) {
    tft.fillRect(PB_X, PB_Y, PB_W, PB_H, UI_BG);
    tft.drawRect(PB_X, PB_Y, PB_W, PB_H, UI_FG);
    if (fill > 0) tft.fillRect(PB_X + 1, PB_Y + 1, fill, PB_H - 2, UI_FG);
  } else {
    tft.fillRect(PB_X + 1 + lastPbFill, PB_Y + 1, fill - lastPbFill, PB_H - 2, UI_FG);  // only the new part
  }
  lastPbFill = fill;
}
void updateArtistLine() {
  tft.fillRect(10, ARTIST_Y, 300, 18, UI_BG);
  if (currentArtist[0] != '\0') {
    char shown[48];
    shortenForDisplay(shown, sizeof(shown), currentArtist, 300, 2);
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(UI_FG, UI_BG);
    tft.drawString(shown, 10, ARTIST_Y, 2);
  }
}
void updatePlayButton() {
  tft.fillRect(PLAY_X + 1, PLAY_Y + 1, PLAY_W - 2, PLAY_H - 2, UI_BG);
  drawButton(PLAY_X, PLAY_Y, PLAY_W, PLAY_H, playing ? "Pause" : "Play");
}
void updateVolumeText() {
  tft.fillRect(85, 10, 150, 20, UI_BG);
  char v[16];
  snprintf(v, sizeof(v), "%d%%", (int)(volume * 100 + 0.5f));
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString(v, 160, 20, 2);
}
void updateStatusText() {
  tft.setTextColor(UI_FG, UI_BG);
  if (screen == Screen::NowPlaying) {
    tft.fillRect(85, 32, 150, 12, UI_BG);
    tft.setTextDatum(MC_DATUM);
    tft.drawString(statusText(), 160, 38, 1);
  } else {
    tft.fillRect(92, 8, 136, 24, UI_BG);
    tft.setTextDatum(MC_DATUM);
    tft.drawString(statusText(), 160, 20, 2);
  }
}
void updateShuffleButton() { drawToggle(SHUF_X, SHUF_Y, SHUF_W, SHUF_H, "Shuffle", shuffle); }

// ======================= full-screen draws (screen/track change only) =======================
void drawList() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString("Music", 10, 8, 4);
  updateStatusText();
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  if (trackCount > (size_t)MAX_VISIBLE) {
    char range[24];
    snprintf(range, sizeof(range), "%d-%d/%u",
             scrollOffset + 1, scrollOffset + visibleRows(), (unsigned)trackCount);
    tft.drawString(range, 232, 14, 2);
  }
  if (trackCount == 0) { tft.drawString("No tracks in /music", 10, LIST_TOP, LIST_FONT); return; }
  int rows = visibleRows();
  for (int i = 0; i < rows; i++) {
    int idx = scrollOffset + i;
    int top = LIST_TOP + i * ROW_H;
    if (idx == selected) { tft.fillRect(0, top, tft.width(), ROW_H, UI_FG); tft.setTextColor(UI_BG, UI_FG); }
    else                 { tft.setTextColor(UI_FG, UI_BG); }
    char shown[NAME_LEN];
    shortenForDisplay(shown, sizeof(shown), trackNames[idx], 300, LIST_FONT);
    tft.setTextDatum(TL_DATUM);
    tft.drawString(shown, 10, top + 9, LIST_FONT);
    tft.drawFastHLine(0, top + ROW_H - 1, tft.width(), UI_FG);
  }
  if (trackCount > (size_t)MAX_VISIBLE) {
    drawButton(SUP_X, SUP_Y, SUP_W, SUP_H, "Up");
    drawButton(SDN_X, SDN_Y, SDN_W, SDN_H, "Down");
  }
}
void drawNowPlaying() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  char shown[NAME_LEN];
  shortenForDisplay(shown, sizeof(shown), trackNames[selected], 250, 2);
  tft.drawString(shown, 10, TITLE_Y, 2);
  drawClownfish(268, 48);
  updateArtistLine();
  updateProgressBar(true);
  drawButton(BACK_X, BACK_Y, BACK_W, BACK_H, "Back");
  drawButton(SCR_X,  SCR_Y,  SCR_W,  SCR_H,  "Screen");
  drawButton(PREV_X, PREV_Y, PREV_W, PREV_H, "Prev");
  updatePlayButton();
  drawButton(NEXT_X, NEXT_Y, NEXT_W, NEXT_H, "Next");
  drawButton(VDN_X,  VDN_Y,  VDN_W,  VDN_H,  "Vol-");
  updateShuffleButton();
  drawButton(VUP_X,  VUP_Y,  VUP_W,  VUP_H,  "Vol+");
  updateVolumeText();
  updateStatusText();
}
void draw() {
  tft.fillScreen(UI_BG);
  if (screen == Screen::NowPlaying && selected >= 0) drawNowPlaying();
  else { screen = Screen::List; drawList(); }
}

// ======================= playback =======================
// Copies a fixed-width, space/NUL padded ID3v1 field and trims the padding.
void copyId3Field(char* dst, size_t dstSize, const char* src, size_t srcLen) {
  size_t n = srcLen < dstSize - 1 ? srcLen : dstSize - 1;
  memcpy(dst, src, n);
  dst[n] = '\0';
  for (size_t i = 0; i < n; i++) if (dst[i] == '\0') { n = i; break; }
  while (n > 0 && (dst[n - 1] == ' ' || dst[n - 1] == '\0')) dst[--n] = '\0';
}
// ID3v1: "TAG" + title[30] + artist[30] + ... in the last 128 bytes. Read before playback starts;
// an ID3v2 artist (from the library parser during playback) replaces it.
void readId3v1Artist() {
  File* f = currentFile();
  if (!f || f->size() < 256) return;
  char tag[128];
  bool ok = f->seek(f->size() - sizeof(tag)) && f->read((uint8_t*)tag, sizeof(tag)) == sizeof(tag);
  f->seek(0);
  if (ok && memcmp(tag, "TAG", 3) == 0) copyId3Field(currentArtist, sizeof(currentArtist), tag + 33, 30);
}

// userAction: Next/Prev/list tap. The library's "discard the output buffer" step in
// AudioPlayer::writeEnd() calls flush(), which A2DPStream does not override (BaseStream::flush only
// empties a small char buffer), so ~116 ms of the old track would still play. Clear it ourselves.
// Not on auto-advance: there the buffer holds the real ending of the previous track.
bool startTrack(int idx, bool userAction) {
  if (idx < 0 || idx >= (int)trackCount) return false;
  selected = idx;
  currentArtist[0] = '\0';
  artistDirty = false;
  lastPbFill = -1;
  char path[NAME_LEN + 8];
  snprintf(path, sizeof(path), "%s/%s", MUSIC_DIR, trackNames[idx]);
  if (userAction) a2dpOut.clear();
  bool ok = audioPlayer.setPath(path);   // decoder is reset in place, no free/malloc
  if (ok) readId3v1Artist();
  playing = ok;
  screen = Screen::NowPlaying;
  fullRedraw = true;
  Serial.printf("[play] %s -> %s | free=%u max=%u\n", path, ok ? "ok" : "OPEN FAILED",
                ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  return ok;
}
int nextIndex() {
  if (trackCount == 0) return -1;
  if (shuffle && trackCount > 1) {
    int idx;
    do { idx = (int)random((long)trackCount); } while (idx == selected);
    return idx;
  }
  int idx = selected + 1;
  if (idx >= (int)trackCount) idx = 0;
  return idx;
}
int prevIndex() {
  if (trackCount == 0) return -1;
  int idx = selected - 1;
  if (idx < 0) idx = (int)trackCount - 1;
  return idx;
}
// Track finished: start the next one, skipping files that fail to open. Retries happen here in one
// go, because a failed startTrack() clears `playing` and loop() would never come back to retry.
void advanceAfterEnd() {
  for (size_t tries = 0; tries < trackCount; tries++) {
    if (startTrack(nextIndex(), false)) return;
  }
  playing = false;                               // nothing playable: stop
  if (screenOn && screen == Screen::NowPlaying) updatePlayButton();
}
void seekTo(float frac) {
  File* f = currentFile();
  if (!f || f->size() == 0) return;
  if (frac < 0) frac = 0;
  if (frac > 0.99f) frac = 0.99f;
  f->seek((size_t)(frac * f->size()));
  audioDecoder.reset();                  // decoder re-syncs on the next MP3 frame header
  updateProgressBar(true);
}
void onMeta(MetaDataType type, const char* str, int len) {
  if (type != Artist || str == nullptr || len <= 0) return;   // len 0 used to copy 47 bytes
  char tmp[sizeof(currentArtist)];
  size_t n = (size_t)len < sizeof(tmp) ? (size_t)len : sizeof(tmp) - 1;
  strncpy(tmp, str, n);
  tmp[n] = '\0';
  if (tmp[0] == '\0') return;                    // keep the ID3v1 artist instead of blanking it
  memcpy(currentArtist, tmp, sizeof(tmp));
  artistDirty = true;
}

// ======================= input =======================
void handleTap(int x, int y) {
  switch (screen) {
    case Screen::List:
      if (trackCount > (size_t)MAX_VISIBLE) {
        if (inRect(x, y, SUP_X, SUP_Y, SUP_W, SUP_H)) {
          scrollOffset -= MAX_VISIBLE; if (scrollOffset < 0) scrollOffset = 0;
          fullRedraw = true; return;
        }
        if (inRect(x, y, SDN_X, SDN_Y, SDN_W, SDN_H)) {
          int maxOffset = (int)trackCount - MAX_VISIBLE;
          scrollOffset += MAX_VISIBLE; if (scrollOffset > maxOffset) scrollOffset = maxOffset;
          fullRedraw = true; return;
        }
      }
      if (y >= LIST_TOP && trackCount > 0) {
        int row = (y - LIST_TOP) / ROW_H;
        if (row >= 0 && row < visibleRows()) {
          int idx = scrollOffset + row;
          if (idx == selected) { screen = Screen::NowPlaying; fullRedraw = true; }
          else                 { startTrack(idx, true); }
        }
      }
      break;

    case Screen::NowPlaying:
      if (inRect(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) {
        screen = Screen::List; fullRedraw = true;
      } else if (inRect(x, y, SCR_X, SCR_Y, SCR_W, SCR_H)) {
        screenOff();
      } else if (inRect(x, y, PB_X, PB_HIT_Y, PB_W, PB_HIT_H)) {
        seekTo((float)(x - PB_X) / (float)PB_W);
      } else if (inRect(x, y, PLAY_X, PLAY_Y, PLAY_W, PLAY_H)) {
        playing = !playing;
        updatePlayButton();
        updateStatusText();
      } else if (inRect(x, y, PREV_X, PREV_Y, PREV_W, PREV_H)) {
        startTrack(prevIndex(), true);
      } else if (inRect(x, y, NEXT_X, NEXT_Y, NEXT_W, NEXT_H)) {
        startTrack(nextIndex(), true);
      } else if (inRect(x, y, SHUF_X, SHUF_Y, SHUF_W, SHUF_H)) {
        shuffle = !shuffle;
        updateShuffleButton();
      } else if (inRect(x, y, VDN_X, VDN_Y, VDN_W, VDN_H)) {
        volume -= 0.1f; if (volume < 0.0f) volume = 0.0f;
        audioPlayer.setVolume(volume);
        updateVolumeText();
      } else if (inRect(x, y, VUP_X, VUP_Y, VUP_W, VUP_H)) {
        volume += 0.1f; if (volume > 1.0f) volume = 1.0f;
        audioPlayer.setVolume(volume);
        updateVolumeText();
      }
      break;
  }
}

// ======================= SD scan =======================
bool isMp3Name(const char* name) {
  size_t n = strlen(name);
  return n > 4 && strcasecmp(name + n - 4, ".mp3") == 0;
}
int compareNames(const void* a, const void* b) { return strcasecmp((const char*)a, (const char*)b); }
void scanMusic() {
  trackCount = 0;
  File dir = SD.open(MUSIC_DIR);
  if (!dir || !dir.isDirectory()) { Serial.println("[sd] no /music folder"); return; }
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char* name = f.name();
    bool keep = !f.isDirectory() && name[0] != '.' && isMp3Name(name) && strlen(name) < NAME_LEN;
    if (keep && trackCount < MAX_TRACKS) {
      strcpy(trackNames[trackCount], name);
      trackCount++;
    }
    f.close();
  }
  dir.close();
  qsort(trackNames, trackCount, NAME_LEN, compareNames);   // alphabetical list
  Serial.printf("[sd] found %u tracks\n", (unsigned)trackCount);
}

// ======================= setup / loop =======================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n[player] boot");

  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, BL_ON);
  randomSeed(esp_random());

  tft.init();
  tft.setRotation(1);
  tft.fillScreen(UI_BG);
  touch.begin();

  if (SD.begin(PIN_SD_CS)) Serial.printf("[sd] ok, type=%d\n", SD.cardType());
  else                     Serial.println("[sd] mount FAILED");
  scanMusic();

  auto cfg = a2dpOut.defaultConfig(TX_MODE);
  cfg.name                = HEADPHONE_NAME;
  cfg.auto_reconnect      = true;
  cfg.silence_on_nodata   = true;     // also selects StartOnConnect in A2DPStream
  cfg.wait_for_connection = false;    // UI runs while connecting; audio is gated in loop()
  cfg.buffer_size         = A2DP_BUF_BYTES;
  cfg.tx_write_timeout_ms = A2DP_WRITE_TIMEOUT_MS;  // default -1 waits forever once BT stops reading
  // get_audio_state() is only updated when a callback is registered (BluetoothA2DPSource.cpp:670-673),
  // so track the state ourselves. Registered before begin() so the first STARTED is not missed.
  a2dpOut.source().set_on_audio_state_changed([](esp_a2d_audio_state_t state, void*) {
    streaming = (state == ESP_A2D_AUDIO_STATE_STARTED);
  });
  a2dpOut.begin(cfg);
  // Non-blocking read for the BT callback: empty buffer -> 0 bytes -> silence_on_nodata sends zeros.
  static_cast<BufferRTOS<uint8_t>&>(a2dpOut.buffer()).setReadMaxWait(0);

  audioDecoder.addNotifyAudioChange(rateWatcher);
  audioPlayer.setMetadataCallback(onMeta, SELECT_ID3V2); // must be before begin(); ID3v1 read by hand
  audioPlayer.setVolume(volume);
  audioPlayer.setDelayIfOutputFull(0);                  // never sleep 100 ms inside copy()
  audioPlayer.begin(0, false);                          // allocates the decoder once
  audioPlayer.setAutoNext(false);                       // after begin(): begin() overwrites it
  audioPlayer.setVolume(volume);

  lastActivityMs = millis();
  Serial.printf("[player] ready | free=%u max=%u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
}

void loop() {
  // ---------- connection state ----------
  bool c = a2dpOut.isConnected();
  if (c != connected) {
    connected = c;
    Serial.printf("[bt] %s | free=%u max=%u\n", c ? "connected" : "disconnected",
                  ESP.getFreeHeap(), ESP.getMaxAllocHeap());
    if (!c && playing) playing = false;          // headphones gone -> pause, like a wired iPod
    if (!c) { a2dpOut.clear(); streaming = false; }  // nobody drains it now; don't replay stale audio
    if (screenOn) {
      updateStatusText();
      if (screen == Screen::NowPlaying) updatePlayButton();
    }
  }

  static bool loggedStreaming = false;
  if (streaming != loggedStreaming) {
    loggedStreaming = streaming;
    Serial.printf("[bt] audio stream %s\n", loggedStreaming ? "started" : "stopped");
  }

  // ---------- audio: only when the user wants it AND the stream is running ----------
  if (playing && connected && streaming) {
    size_t copied = audioPlayer.copy();
    File* f = currentFile();
    // End of file: nothing left to read. Don't wait for the library's 500 ms timeout
    // (isActive() going false), which leaves the A2DP buffer empty. isActive() stays as a fallback.
    bool atEof = copied == 0 && (f == nullptr || f->available() == 0);
    if (atEof || !audioPlayer.isActive()) advanceAfterEnd();
  }

  uint32_t now = millis();

  // ---------- touch ----------
  if (now - lastTouchMs >= TOUCH_INTERVAL_MS) {
    lastTouchMs = now;
    TouchPoint p = touch.getTouch();
    bool touchIsDown = p.zRaw > TOUCH_MIN_PRESSURE;
    if (touchIsDown && !touchWasDown) {
      lastActivityMs = now;
      if (!screenOn) screenWake();               // wake tap does not press anything
      else           handleTap(p.x, p.y);
    }
    touchWasDown = touchIsDown;
  }

  if (screenOn && now - lastActivityMs > SCREEN_TIMEOUT_MS) screenOff();

  // ---------- display ----------
  if (screenOn) {
    if (fullRedraw) {
      fullRedraw = false;
      draw();
    } else if (screen == Screen::NowPlaying && now - lastProgressMs > 500) {
      lastProgressMs = now;
      updateProgressBar(false);                  // draws only when a pixel changed
      if (artistDirty) { artistDirty = false; updateArtistLine(); }
    }
  }

  if (now - lastHeapLogMs > 10000) {
    lastHeapLogMs = now;
    Serial.printf("[mem] free=%u max=%u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  }
}