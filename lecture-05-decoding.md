# Lecture 5 notes: Digital Audio and MP3 Decoding (M5)

Goal of the assignment: read the bitrate and sample rate out of a real MP3 frame
header, then measure how fast the ESP32 decodes MP3 relative to real time.
I did not write a decoder; libhelix does that. I wrote two one-line field readers
and interpreted the measurements.

## Setup

- Added libhelix to `lib_deps`: `https://github.com/pschatzmann/arduino-libhelix.git`
- Decode test lives in `src/decode_test.cpp`, called once from `setup()` after `scanMusic()`.
- confirm `platformio.ini` is pinned to `espressif32 @ 6.12.0` 

## Step 1: Read the header fields

### The two readers I wrote

The tables are fixed by the MPEG-1 Layer III spec. Each reader isolates a bit-field
from the third header byte (shift it down, mask off the rest) and uses it as an index.

```cpp
static const int BITRATE_KBPS[16] =
  {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0}; // 0=free, 15=bad

static const long SAMPLERATE_HZ[4] = {44100, 48000, 32000, 0};           // 3 = reserved

int mp3BitrateKbps(const uint8_t* h) {
  uint8_t index = (h[2] >> 4) & 0x0F;   // top four bits of h[2]
  return BITRATE_KBPS[index];
}

long mp3SampleRateHz(const uint8_t* h) {
  uint8_t index = (h[2] >> 2) & 0x03;   // bits 3..2 of h[2]
  return SAMPLERATE_HZ[index];
}
```

### Problem: first run failed with "no frame found"

First serial output:

```
card type=3 size=29820 MB
...
found 5 tracks
first frame at byte -1
no frame found
```

Cause: the scaffold's frame scanner only searched the first 1,024 bytes of the file.
Real files start with an ID3v2 metadata tag (title/artist/cover art) that is larger
than that, so the first audio frame sat past the search window. A bigger raw scan is
unsafe, because embedded JPEG cover art contains `0xFF 0xEx` bytes (JPEG APPn markers)
that look exactly like a frame sync word and would produce a false hit.

### Fix: skip the ID3v2 tag by its declared size, then scan

The tag size is a "syncsafe" integer in bytes 6-9 of the tag header: 7 bits per byte,
top bit always 0 so it can never look like a sync word.

```cpp
static long findFirstFrame(File &f) {
  uint8_t h[10];
  f.seek(0);
  if (f.read(h, 10) != 10) return -1;

  long base = 0;
  if (h[0] == 'I' && h[1] == 'D' && h[2] == '3') {        // ID3v2 tag present
    long size = ((long)(h[6] & 0x7F) << 21) |             // syncsafe: 7 bits per byte
                ((long)(h[7] & 0x7F) << 14) |
                ((long)(h[8] & 0x7F) <<  7) |
                 (long)(h[9] & 0x7F);
    base = 10 + size;                                     // skip header + tag body
    Serial.printf("ID3 tag: %ld bytes, audio starts at %ld\n", size, base);
  }

  uint8_t b[512];                                         // scan from there (past the art)
  f.seek(base);
  int n = f.read(b, sizeof(b));
  for (int i = 0; i < n - 1; i++)
    if (b[i] == 0xFF && (b[i + 1] & 0xE0) == 0xE0)
      return base + i;
  return -1;
}
```

### Second problem: a 48 kHz file

With the fix, the first track I tested reported 48,000 Hz, but I encoded my library
at 44,100 Hz with ffmpeg. That track had been copied in without going through the
ffmpeg pipeline. Decision: standardize the whole library to 44.1 kHz stereo (re-convert
through the ffmpeg command), so the Bluetooth player in Lecture 6 can assume one
sample rate. I removed the stray file and the non-audio test files.

### Working output (44.1 kHz file)

```
ID3 tag: 1623 bytes, audio starts at 1633
first frame at byte 1633
header ff fb 50 64 -> 64 kbps, 44100 Hz
predicted frame length: 208 or 209 bytes
```

### Verifying the readers by hand (ff fb 50 64)

```
h[1] = 0xFB = 1111 1011   -> sync ok, MPEG-1 (11), Layer III (01)
h[2] = 0x50 = 0101 0000
              \__/ \/
            idx 5   0
          bitrate  samplerate
```

- bitrate index = (0x50 >> 4) & 0x0F = 0101 = 5  -> BITRATE_KBPS[5]  = 64 kbps  (matches)
- samplerate index = (0x50 >> 2) & 0x03 = 00 = 0 -> SAMPLERATE_HZ[0] = 44100 Hz (matches)

Prediction for this step was 44,100 Hz (that is how I encoded the files); confirmed.

### Observation on the 64 kbps

64 kbps is implausibly low for music. The first frame is the Xing/LAME info frame,
a standard metadata frame at the start of an encoded MP3 that decodes to silence and
declares a low nominal bitrate. The real audio frames are VBR (`-q:a 2`), so their
bitrate varies and is higher. Not a problem; expected.

## Step 2: Measure the decode

Prediction: real-time factor above 5. Reasoning: Lecture 4 showed the SD card delivers
~1,500 kB/s against the ~16-40 kB/s a file needs, so reads are negligible, and MP3
decoding on a 240 MHz core is known to run comfortably faster than real time.

Output:

```
decoder heap use: 31144 bytes
frames=345 first_len=2304 (stereo should be 2304)
SD read 197225 us, decode 1531173 us
audio 9.01 s / decode 1.531 s = real-time factor 5.9
```

`first_len = 2304` = 1,152 samples/channel x 2 channels, confirming stereo MPEG-1.
Result (5.9) matched the "above 5" prediction.

Note: the scaffold's `audioSec` line originally hardcoded 44100. I changed it to use
the sample rate read from the header, which is the correct form (no effect now that
every file is 44.1 kHz):

```cpp
float audioSec = pcmSamples / 2.0f / (float)sr;   // sr from mp3SampleRateHz()
```

## Step 3: Conclusions

**Q1. What fraction of one CPU core does decoding use, and how much is left?**
1 / 5.9 = 0.17, so decoding uses about 17% of one core during playback. About 83% of
that core is free for the display and touch, and the whole second core is free for the
Bluetooth stack. Comfortable headroom.

**Q2. Decode time vs SD read time, and where would a stutter come from?**
Decode 1,531,173 us vs SD read 197,225 us for the same 256 KiB: decoding takes about
7.8x as long as reading. Producing audio is CPU-bound, not storage-bound. A stutter
would therefore come from the CPU being pulled off decoding (for example a long
full-screen redraw during a track change), not from the SD card. This is why the UI
must stay non-blocking.

**Q3. Decoder heap use vs available heap, and is there room for Bluetooth?**
The decoder uses 31,144 bytes, about 9% of the ~340,000 bytes free measured in
Lecture 3. Plenty of room for the decoder. Bluetooth is the larger memory consumer and
will be measured in Lecture 6, but there is clear headroom.

## Facts for hardware.md

- libhelix (0.9.5) decoder initial heap use: ~31.1 KB.
- MP3 decode real-time factor: ~5.9 at 44.1 kHz stereo VBR (~17% of one 240 MHz core).
- Decode time is ~7.8x the SD read time for the same data: decoding is CPU-bound.
- Decoded frame size: 2,304 int16 values (1,152 samples/channel, stereo) = 4,608 bytes PCM.
- Audio library is standardized to 44.1 kHz stereo (ffmpeg `-ar 44100 -ac 2 -q:a 2`).

## Open TODOs

- Confirm `platformio.ini` platform is `espressif32 @ 6.12.0`.
- Commit with the real-time factor in the message.
```
