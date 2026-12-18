#include <stdint.h>
#include <Arduino.h>
#include <SD.h>
#include "MP3DecoderHelix.h"
using namespace libhelix;

// Index i holds the kbps that bitrate index i means, for MPEG-1 Layer III.
// Index 0 ("free") and 15 ("bad") are not real rates, so the table stores 0 for them.
static const int BITRATE_KBPS[16] =
  {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0};

static const long SAMPLERATE_HZ[4] = {44100, 48000, 32000, 0};   // index 3 is reserved

// h points to 4 header bytes. Return the bitrate in kbps, or 0 if the index is free/bad.
int mp3BitrateKbps(const uint8_t* h) {
  // TODO: index = top 4 bits of h[2], i.e. (h[2] >> 4) & 0x0F ; return BITRATE_KBPS[index]
  int bitindex = (h[2] >> 4) & 0x0F ;
  return BITRATE_KBPS[bitindex];
}

// Return the sample rate in Hz, or 0 if the index is reserved.
long mp3SampleRateHz(const uint8_t* h) {
  int bitindex((h[2] >> 2) & 0x03);
  return SAMPLERATE_HZ[bitindex];
}

using namespace libhelix;                 // the standalone libhelix lives in this namespace

// ---- decode counters, filled by the callback ----
static uint32_t frames = 0, pcmSamples = 0, firstLen = 0;

// The callback: libhelix calls this once per decoded frame.
// "MP3FrameInfo &info" is a reference (another name for the caller's object, not a copy).
// Some library versions add a 4th argument "void*"; if it will not compile, check the header.
static void onFrame(MP3FrameInfo &info, int16_t *pcm, size_t len, void* ref) {
  if (frames == 0) firstLen = len;
  frames++;
  pcmSamples += len;                      // never Serial.print here: it would distort timing
}

// Find the offset of the first frame: first place with 0xFF then top-3-bits-set.
static long findFirstFrame(File &f) {
  uint8_t h[10];
  f.seek(0);
  if (f.read(h, 10) != 10) return -1;

  long base = 0;                                   // where audio begins
  if (h[0] == 'I' && h[1] == 'D' && h[2] == '3') { // an ID3v2 tag is present
    long size = ((long)(h[6] & 0x7F) << 21) |      // syncsafe: 7 bits per byte
                ((long)(h[7] & 0x7F) << 14) |
                ((long)(h[8] & 0x7F) <<  7) |
                 (long)(h[9] & 0x7F);
    base = 10 + size;                              // skip the 10-byte header + the tag body
    Serial.printf("ID3 tag: %ld bytes, audio starts at %ld\n", size, base);
  }

  uint8_t b[512];                                  // now scan a small window from there
  f.seek(base);
  int n = f.read(b, sizeof(b));
  for (int i = 0; i < n - 1; i++)
    if (b[i] == 0xFF && (b[i + 1] & 0xE0) == 0xE0)
      return base + i;
  return -1;
}

void decodeTest(const char* path) {
  File f = SD.open(path);
  if (!f) { Serial.println("open failed"); return; }

  long start = findFirstFrame(f);
  Serial.printf("first frame at byte %ld\n", start);
  if (start < 0) { Serial.println("no frame found"); f.close(); return; }

  uint8_t head[4];
  f.seek(start);
  f.read(head, 4);
  int  kbps = mp3BitrateKbps(head);       // YOUR function
  long sr   = mp3SampleRateHz(head);       // YOUR function
  Serial.printf("header %02x %02x %02x %02x -> %d kbps, %ld Hz\n",
                head[0], head[1], head[2], head[3], kbps, sr);
  if (kbps > 0 && sr > 0) {
    long predicted = (144L * kbps * 1000) / sr;         // frame bytes, before padding
    Serial.printf("predicted frame length: %ld or %ld bytes\n", predicted, predicted + 1);
  }

  // ---- decode timing ----
  constexpr size_t   CHUNK = 2048;
  constexpr uint32_t BYTE_LIMIT = 262144;               // decode ~256 KiB
  static uint8_t buf[CHUNK];
  frames = 0; pcmSamples = 0; firstLen = 0;

  uint32_t heapBefore = ESP.getFreeHeap();
  MP3DecoderHelix mp3(onFrame);
  mp3.begin();
  Serial.printf("decoder heap use: %lu bytes\n", (unsigned long)(heapBefore - ESP.getFreeHeap()));

  f.seek(start);                                        // start at the first frame
  uint32_t fed = 0, readUs = 0, decodeUs = 0;
  while (fed < BYTE_LIMIT) {
    uint32_t t0 = micros();
    size_t got = f.read(buf, CHUNK);
    readUs += micros() - t0;
    if (got == 0) break;
    t0 = micros();
    mp3.write(buf, got);                                // decoding happens in here
    decodeUs += micros() - t0;
    fed += got;
  }
  mp3.end();
  f.close();

  float audioSec  = pcmSamples / 2.0f / 44100.0f;       // stereo, 44.1 kHz
  float decodeSec = decodeUs / 1e6f;
  Serial.printf("frames=%lu first_len=%lu (stereo should be 2304)\n",
                (unsigned long)frames, (unsigned long)firstLen);
  Serial.printf("SD read %lu us, decode %lu us\n",
                (unsigned long)readUs, (unsigned long)decodeUs);
  if (decodeSec > 0)
    Serial.printf("audio %.2f s / decode %.3f s = real-time factor %.1f\n",
                  audioSec, decodeSec, audioSec / decodeSec);
}