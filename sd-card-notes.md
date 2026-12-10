Step 1: Entries would appear in the order they were created. Long one might be truncated.

Step 2.
Predict that: CARD_SDHC and size = 32000
Actual output: entry 0x400805e4
card type=3 size=29820 MB
After removing: SD mount failed

Step 3: #pragma once

bool hasMp3Extension(const char* name);

#include "track_filter.h"
#include <string.h>
#include <strings.h>
bool hasMp3Extension(const char* name){
    uint8_t length = strlen(name);
    char str[] = ".mp3";
    if (strcasecmp(name + (length -4), str ) == 0){
        return true;
    }
}

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <XPT2046_Bitbang.h>
#include <SD.h>
#include <SPI.h>
#include "track_filter.h"

constexpr uint8_t  PIN_SD_SCK  = 18;
constexpr uint8_t  PIN_SD_MISO = 19;
constexpr uint8_t  PIN_SD_MOSI = 23;
constexpr uint8_t  PIN_SD_CS   = 5;
constexpr uint32_t SD_HZ       = 20000000;   // clock after initialization

SPIClass sdSpi(VSPI);   // an object that controls the VSPI controller

bool mountSd() {
  sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  if (!SD.begin(PIN_SD_CS, sdSpi, SD_HZ)) {          // false: no card, or no FAT filesystem
    Serial.println("SD mount failed");
    return false;
  }
  uint8_t type = SD.cardType();                       // CARD_NONE, CARD_MMC, CARD_SD, CARD_SDHC
  uint64_t mb  = SD.cardSize() / (1024ULL * 1024ULL); // cardSize() returns bytes
  Serial.printf("card type=%u size=%llu MB\n", type, mb);
  return true;
}

constexpr size_t MAX_TRACKS = 64;
constexpr size_t NAME_LEN   = 64;                       // includes the terminator
static char   trackNames[MAX_TRACKS][NAME_LEN];         // static: lives for the whole run
static size_t trackCount = 0;
char dot[] = ".";

void copyName(char* dst, size_t dstSize, const char* src) {
  strncpy(dst, src, dstSize - 1);   // copies at most dstSize-1 chars. Does NOT add a terminator
  dst[dstSize - 1] = '\0';          // if src was too long, so we always write it ourselves
}

void scanMusic() {
  trackCount = 0;
  File dir = SD.open("/music");
  if (!dir || !dir.isDirectory()) { Serial.println("no /music folder"); return; }

  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char* name = f.name();     // valid only until f changes: copy it before the next iteration
    // TODO A: skip directories (f.isDirectory())
    if (f.isDirectory() == false){
      Serial.println("Skipped");
      Serial.println(name);
      continue;
    }
    // TODO B: skip names that start with '.'
    
    if (strcasecmp(name, dot ) == 0){
      Serial.println("Skipped");
      Serial.println(name);
      continue;
    }
    // TODO C: skip names for which hasMp3Extension(name) is false
    if (hasMp3Extension(name) == false){
      Serial.println("Skipped");
      Serial.println(name);
      continue;
    }
    // TODO D: skip names with strlen(name) >= NAME_LEN, and print a warning with the name
    if (strlen(name) >= NAME_LEN){
      Serial.println("Name too long");
      Serial.println(name);
      continue;
    }
    // TODO E: stop the loop when trackCount == MAX_TRACKS
    if (trackCount == MAX_TRACKS){
      Serial.println('All tracks done');
      break;
    }
    // TODO F: copyName into trackNames[trackCount], then trackCount++
    strcpy(trackNames[trackCount], name);
    trackCount++;

  }
  dir.close();
  Serial.printf("found %u tracks\n", (unsigned)trackCount);
}

void setup() {
  Serial.begin(115200);
  mountSd();
  scanMusic();
  Serial.println("printing one name and path now --------");
  File dir = SD.open("/music");
  File f = dir.openNextFile();
  Serial.println(f.name());
  Serial.println(f.path());
  
}

void loop() {
}

Output: entry 0x400805e4
card type=3 size=29820 MB
does not have .mp3 extensions
notes.txt
is a folder : skipped
old
found 8 tracks
printing one name and path now --------
01 Never Gonna Give You Up (2022 Remaster).mp3
/music/01 Never Gonna Give You Up (2022 Remaster).mp3


3. Output: chunk=64 run=2 bytes=262144 time=209681 us throughput=1220.90 KiB/s
chunk=64 run=3 bytes=262144 time=209733 us throughput=1220.60 KiB/s
chunk=512 run=1 bytes=262144 time=174811 us throughput=1464.44 KiB/s
chunk=512 run=2 bytes=262144 time=174867 us throughput=1463.97 KiB/s
chunk=512 run=3 bytes=262144 time=174866 us throughput=1463.98 KiB/s
chunk=2048 run=1 bytes=262144 time=171249 us throughput=1494.90 KiB/s
chunk=2048 run=2 bytes=262144 time=171276 us throughput=1494.66 KiB/s
chunk=2048 run=3 bytes=262144 time=171270 us throughput=1494.72 KiB/s
chunk=8192 run=1 bytes=262144 time=170218 us throughput=1503.95 KiB/s
chunk=8192 run=2 bytes=262144 time=170246 us throughput=1503.71 KiB/s
chunk=8192 run=3 bytes=262144 time=170205 us throughput=1504.07 KiB/s
chunk=16384 run=1 bytes=262144 time=169994 us throughput=1505.94 KiB/s
chunk=16384 run=2 bytes=262144 time=170009 us throughput=1505.80 KiB/s
chunk=16384 run=3 bytes=262144 time=170067 us throughput=1505.29 KiB/s

Code: #include <Arduino.h>
#include <TFT_eSPI.h>
#include <XPT2046_Bitbang.h>
#include <SD.h>
#include <SPI.h>
#include "track_filter.h"

constexpr uint8_t  PIN_SD_SCK  = 18;
constexpr uint8_t  PIN_SD_MISO = 19;
constexpr uint8_t  PIN_SD_MOSI = 23;
constexpr uint8_t  PIN_SD_CS   = 5;
constexpr uint32_t SD_HZ       = 20000000;   // clock after initialization

SPIClass sdSpi(VSPI);   // an object that controls the VSPI controller

bool mountSd() {
  sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  if (!SD.begin(PIN_SD_CS, sdSpi, SD_HZ)) {
    Serial.println("SD mount failed");
    return false;
  }
  uint8_t type = SD.cardType();
  uint64_t mb  = SD.cardSize() / (1024ULL * 1024ULL);
  Serial.printf("card type=%u size=%llu MB\n", type, mb);
  return true;
}

constexpr size_t MAX_TRACKS = 64;
constexpr size_t NAME_LEN   = 64;
static char trackNames[MAX_TRACKS][NAME_LEN];
static size_t trackCount = 0;
char dot[] = ".";

void copyName(char* dst, size_t dstSize, const char* src) {
  strncpy(dst, src, dstSize - 1);
  dst[dstSize - 1] = '\0';
}

void scanMusic() {
  trackCount = 0;
  File dir = SD.open("/music");
  if (!dir || !dir.isDirectory()) {
    Serial.println("no /music folder");
    return;
  }

  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char* name = f.name();

    // TODO A: skip directories
    if (f.isDirectory() == true){
      Serial.println("is a folder : skipped");
      Serial.println(name);
      continue;
    }

    // TODO B: skip names that start with '.'
    if (strcasecmp(name, dot) == 0){
      Serial.println("name starts with a dot: skipped");
      Serial.println(name);
      continue;
    }

    // TODO C: skip names for which hasMp3Extension(name) is false
    if (hasMp3Extension(name) == false){
      Serial.println("does not have .mp3 extensions");
      Serial.println(name);
      continue;
    }

    // TODO D: skip names with strlen(name) >= NAME_LEN
    if (strlen(name) >= NAME_LEN){
      Serial.println("Name too long");
      Serial.println(name);
      continue;
    }

    // TODO E: stop the loop when trackCount == MAX_TRACKS
    if (trackCount == MAX_TRACKS){
      Serial.println("All tracks done");
      break;
    }

    // TODO F: copy name into trackNames
    strcpy(trackNames[trackCount], name);
    trackCount++;
  }

  dir.close();
  Serial.printf("found %u tracks\n", (unsigned)trackCount);
}

constexpr size_t MAX_CHUNK = 16384;
constexpr size_t READ_LIMIT = 262144;

struct ReadResult {
    size_t bytes;
    uint32_t micros;
};

ReadResult timedRead(const char* path, size_t chunk) {

    static uint8_t buf[MAX_CHUNK];

    if (chunk > MAX_CHUNK) {
        chunk = MAX_CHUNK;
    }

    ReadResult r = {0, 0};

    File f = SD.open(path);

    if (!f) {
        return r;
    }

    uint32_t t0 = micros();

    while (r.bytes < READ_LIMIT) {

        size_t n = f.read(buf, chunk);

        if (n == 0) {
            break;
        }

        r.bytes += n;
    }

    r.micros = micros() - t0;

    f.close();

    return r;
}

// NEW: Benchmark constants
constexpr size_t CHUNKS[] = {64, 512, 2048, 8192, 16384};
constexpr int RUNS = 3;
constexpr size_t PATH_LEN = NAME_LEN + sizeof("/music/") - 1;

// NEW: Benchmark function
void benchmarkReads() {

    if (trackCount == 0) {
        Serial.println("No tracks available for benchmark");
        return;
    }

    char path[PATH_LEN];

    snprintf(path, sizeof(path), "/music/%s", trackNames[0]);

    Serial.printf("Benchmarking: %s\n", path);
    Serial.printf("SPI frequency: %lu Hz\n", (unsigned long)SD_HZ);

    for (size_t chunk : CHUNKS) {

        for (int run = 1; run <= RUNS; run++) {

            ReadResult r = timedRead(path, chunk);

            double throughput = 0;

            if (r.micros > 0) {
                throughput = (r.bytes / 1024.0)
                           / (r.micros / 1000000.0);
            }

            Serial.printf(
                "chunk=%zu run=%d bytes=%zu time=%lu us throughput=%.2f KiB/s\n",
                chunk, run, r.bytes,
                (unsigned long)r.micros, throughput
            );
        }
    }
}

void setup() {
  Serial.begin(115200);
  mountSd();
  scanMusic();

  Serial.println("printing one name and path now --------");
  File dir = SD.open("/music");
  File f = dir.openNextFile();
  Serial.println(f.name());
  Serial.println(f.path());

  // NEW: Close diagnostic file handles before benchmarking
  f.close();
  dir.close();

  // NEW: Run the benchmark
  benchmarkReads();
}

void loop() {
}


Step 5: #include <Arduino.h>
#include <TFT_eSPI.h>
#include <XPT2046_Bitbang.h>
#include <SD.h>
#include <SPI.h>
#include "track_filter.h"
#include "debounce.h"

// ---------- hardware ----------
constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;
constexpr int      TOUCH_MIN_PRESSURE = 400;
constexpr uint32_t TOUCH_INTERVAL_MS  = 20;

constexpr uint8_t  PIN_HOLD    = 0;            // BOOT button for now; change to 27 for the slide switch
constexpr uint32_t DEBOUNCE_MS = 30;
constexpr uint8_t  BL_ON  = HIGH;
constexpr uint8_t  BL_OFF = LOW;

// ---------- colors (monotone) ----------
constexpr uint16_t UI_BG = TFT_WHITE;
constexpr uint16_t UI_FG = TFT_BLACK;

// ---------- layout, landscape 320 x 240 ----------
constexpr int LIST_TOP = 40;
constexpr int ROW_H    = 36;
constexpr int BACK_X = 10,  BACK_Y = 10,  BACK_W = 80,  BACK_H = 34;
constexpr int PLAY_X = 100, PLAY_Y = 150, PLAY_W = 120, PLAY_H = 50;

// ---------- track data ----------
constexpr size_t MAX_TRACKS = 64;
constexpr size_t NAME_LEN   = 64;
static char trackNames[MAX_TRACKS][NAME_LEN];
static size_t trackCount = 0;

// ---------- application state ----------
enum class Screen { List, NowPlaying };
Screen screen = Screen::List;
int  selected = -1;
bool playing = false;
bool needsRedraw = true;
bool hold = false;

// ---------- objects ----------
TFT_eSPI tft = TFT_eSPI();
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);
DebouncedInput holdSwitch(PIN_HOLD, DEBOUNCE_MS);
bool touchWasDown = false;
uint32_t lastTouchMs = 0;

// ---------- helpers ----------
bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}
void copyName(char* dst, size_t dstSize, const char* src) {
  strncpy(dst, src, dstSize - 1);   // copies at most dstSize-1 chars. Does NOT add a terminator
  dst[dstSize - 1] = '\0';          // if src was too long, so we always write it ourselves
}
void shortenForDisplay(char* out, size_t outSize, const char* name, int maxPx) {
  copyName(out, outSize, name);
  size_t len = strlen(out);
  while (len > 4 && tft.textWidth(out, 4) > maxPx) {
    len--;                                   // drop one more character
    out[len] = '\0';
    // overwrite the last three kept characters with dots
    out[len - 1] = out[len - 2] = out[len - 3] = '.';
  }
}

void drawButton(int x, int y, int w, int h, const char* label) {
  
  tft.drawRect(x, y, w, h, UI_FG);
  tft.setTextColor(UI_FG, UI_BG);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(label, x + w / 2, y + h / 2, 4);
}

// ---------- drawing ----------
void drawList() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString("Music", 10, 8, 4);
  for (int i = 0; i < trackCount; i++) {
    int top = LIST_TOP + i * ROW_H;
    if (i == selected) {
      tft.fillRect(0, top, tft.width(), ROW_H, UI_FG);
      tft.setTextColor(UI_BG, UI_FG);
    } else {
      tft.setTextColor(UI_FG, UI_BG);
    }
    char shown[NAME_LEN];
    shortenForDisplay(shown, sizeof(shown), trackNames[i], 296);
    tft.drawString(shown, 12, top + 5, 4);
    tft.drawFastHLine(0, top + ROW_H - 1, tft.width(), UI_FG);
    tft.drawFastHLine(0, top + ROW_H - 1, tft.width(), UI_FG);
  }
}

void drawNowPlaying() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString("Now playing", 10, 70, 2);
  char shown[NAME_LEN];                                          // a scratch copy, on the stack
  shortenForDisplay(shown, sizeof(shown), trackNames[selected], 296);
  tft.drawString(shown, 10, 95, 4);
  drawButton(BACK_X, BACK_Y, BACK_W, BACK_H, "Back");
  drawButton(PLAY_X, PLAY_Y, PLAY_W, PLAY_H, playing ? "Pause" : "Play");
}

void draw() {
  tft.fillScreen(UI_BG);
  switch (screen) {
    case Screen::List:       drawList();       break;
    case Screen::NowPlaying: drawNowPlaying(); break;
  }
}

// ---------- hold ----------
void setHold(bool on) {
  hold = on;
  digitalWrite(TFT_BL, on ? BL_OFF : BL_ON);   // TFT_BL (pin 21) comes from your build flags
}

// ---------- the state machine ----------
void handleTap(int x, int y) {
  switch (screen) {
    case Screen::List:
      if (y >= LIST_TOP) {
        int row = (y - LIST_TOP) / ROW_H;
        if (row < trackCount) {
          selected = row;
          playing = false;
          screen = Screen::NowPlaying;
          needsRedraw = true;
        }
      }
      break;
    case Screen::NowPlaying:
      if (inRect(x, y, BACK_X, BACK_Y, BACK_W, BACK_H)) {
        screen = Screen::List;
        needsRedraw = true;
      } else if (inRect(x, y, PLAY_X, PLAY_Y, PLAY_W, PLAY_H)) {
        playing = !playing;
        needsRedraw = true;
      }
      break;
  }
}

constexpr uint8_t  PIN_SD_SCK  = 18;
constexpr uint8_t  PIN_SD_MISO = 19;
constexpr uint8_t  PIN_SD_MOSI = 23;
constexpr uint8_t  PIN_SD_CS   = 5;
constexpr uint32_t SD_HZ       = 20000000; 


SPIClass sdSpi(VSPI);   // an object that controls the VSPI controller

bool mountSd() {
  sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  if (!SD.begin(PIN_SD_CS, sdSpi, SD_HZ)) {
    Serial.println("SD mount failed");
    return false;
  }
  uint8_t type = SD.cardType();
  uint64_t mb  = SD.cardSize() / (1024ULL * 1024ULL);
  Serial.printf("card type=%u size=%llu MB\n", type, mb);
  return true;
}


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

    // TODO A: skip directories
    if (f.isDirectory() == true){
      Serial.println("is a folder : skipped");
      Serial.println(name);
      continue;
    }

    // TODO B: skip names that start with '.'
    if (name[0] == dot){
      Serial.println("name starts with a dot: skipped");
      Serial.println(name);
      continue;
    }

    // TODO C: skip names for which hasMp3Extension(name) is false
    if (hasMp3Extension(name) == false){
      Serial.println("does not have .mp3 extensions");
      Serial.println(name);
      continue;
    }

    // TODO D: skip names with strlen(name) >= NAME_LEN
    if (strlen(name) >= NAME_LEN){
      Serial.println("Name too long");
      Serial.println(name);
      continue;
    }

    // TODO E: stop the loop when trackCount == MAX_TRACKS
    if (trackCount == MAX_TRACKS){
      Serial.println("All tracks done");
      break;
    }

    // TODO F: copy name into trackNames
    strcpy(trackNames[trackCount], name);
    trackCount++;
  }

  dir.close();
  Serial.printf("found %u tracks\n", (unsigned)trackCount);
}

void setup() {
  Serial.begin(115200);
  mountSd();
  scanMusic();
  tft.init();
  tft.setRotation(1);
  touch.begin();
}

void loop() {
  uint32_t now = millis();
  if (now - lastTouchMs >= TOUCH_INTERVAL_MS) {
    lastTouchMs = now;
    TouchPoint p = touch.getTouch();
    bool touchIsDown = p.zRaw > TOUCH_MIN_PRESSURE;
    if (touchIsDown && !touchWasDown && !hold) {
      handleTap(p.x, p.y);
    }
    touchWasDown = touchIsDown;                // still updated while held, so no false tap when hold ends
  }

  if (needsRedraw) {
    needsRedraw = false;
    draw();
  }
}

Can see the list names. If I do it without an SD card, there is no list. I do not see that as a problem at all though.