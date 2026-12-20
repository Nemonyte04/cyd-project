# CYD Bluetooth MP3 Player

A standalone music player built on the ESP32-2432S028R ("Cheap Yellow Display"). It reads MP3 files from an SD card, decodes them on the ESP32, and streams them to Bluetooth headphones. Touchscreen UI to handle al functionalities.


## Features

- **Bluetooth audio:** streams to A2DP headphones or speakers (tested with Sony WH-1000XM4).
- **MP3 playback from SD card:** plays every `.mp3` in `/music`, sorted alphabetically.
- **Track list screen:** a paged list showing 4 tracks at a time, with Up/Down buttons.
- **Now Playing screen:**
  - title, plus the artist read from ID3v2 or ID3v1 tags
  - a progress bar you can tap to seek
  - Prev, Play/Pause and Next
  - Vol- and Vol+, and a Shuffle toggle
  - Bluetooth status and a Screen-off button
- **Automatic next track** (shuffle-included) that skips files that fail to open.
- **Pauses on disconnect,** like unplugging wired headphones.
- **Backlight timeout:**: to save battery

## Hardware

| Part | Details |
|---|---|
| Board | ESP32-2432S028R (ESP32-D0WD-V3, 240 MHz dual-core, 4 MB flash, no PSRAM) |
| Display | 2.8" ILI9341, 320×240, landscape |
| Touch | XPT2046 resistive touch controller |
| Storage | microSD card (FAT32), MP3s in `/music` |
| Audio out | Any Bluetooth A2DP sink (headphones or speaker) |

### Pin map (built into the board)

| Function | Bus | Pins |
|---|---|---|
| Display | HSPI | MOSI 13, MISO 12, SCLK 14, CS 15, DC 2, backlight 21 |
| Touch (bit-banged) | — | MOSI 32, MISO 39, CLK 25, CS 33 |
| SD card | VSPI | SCK 18, MISO 19, MOSI 23, CS 5 |

The display pins are set as build flags in `platformio.ini`. The other pins are constants at the top of `src/main.cpp`.

## Getting started

### 1. Prerequisites

- [PlatformIO](https://platformio.org/) (the VS Code extension or the CLI)
- [ffmpeg](https://ffmpeg.org/) to prepare your music

### 2. Prepare the music
Only runs 44.1 kHz trakc so convert sample as following using ffmpeg: 

```bash
ffmpeg -i input.flac -ar 44100 -ac 2 -q:a 2 output.mp3
```

Then copy the MP3s into a folder named `music` at the root of a FAT32 microSD card:

- File names must be shorter than 64 characters.
- Hidden files (names starting with `.`) are ignored.


### 3. Set your headphones' name

In `src/main.cpp`, set `HEADPHONE_NAME` to the Bluetooth name your headphones advertise:

```cpp
const char* HEADPHONE_NAME = "WH-1000XM4C";
```

I will try to build BT connection UI, to switch speaker/headphones straight from the device.

### 4. Build and flash

```bash
pio run
```

```bash
pio run -t upload
```

```bash
pio device monitor
```

### 5. Use it

1. Put the headphones in pairing mode. The status line changes from `BT searching...` to `BT connected`.
2. Tap a track to start it. Audio begins once the Bluetooth audio stream has started, which can take up to about 10 s after connecting.
3. Tap the progress bar to seek. **Back** returns to the list, and **Screen** turns the display off.

## Configuration

These constants are at the top of `src/main.cpp`:

| Constant | Default | Purpose |
|---|---|---|
| `HEADPHONE_NAME` | `"WH-1000XM4C"` | Bluetooth device to connect to |
| `MUSIC_DIR` | `"/music"` | Folder scanned for MP3s |
| `VOLUME_START` | `0.3` | Initial volume (0.0–1.0) |
| `SCREEN_TIMEOUT_MS` | `15000` | Backlight timeout |
| `A2DP_BUF_BYTES` | `20480` | Bluetooth audio buffer (~116 ms) |
| `MAX_TRACKS` | `64` | Maximum number of tracks listed |

## How it works

```
SD card ──► AudioSourceSD ──► AudioPlayer ──► MP3 decoder (libhelix) ──► volume / fade ──► A2DP buffer ──► Bluetooth
 (VSPI)                       copy() in loop()                                                (FreeRTOS)   (BT task)
```

- **Two tasks share the work.** The Arduino `loop()` reads the file, decodes MP3 frames and writes PCM into a FreeRTOS stream buffer. The Bluetooth stack's task drains that buffer from its own data callback.
- **Audio is gated.** Decoding runs only when the user has pressed play, the headphones are connected, and the A2DP media stream has actually started.
- **Partial redraws**

### Design notes and library pitfalls

The firmware depends on library behaviour that was checked against the library source. The longer notes at the top of `src/main.cpp` explain each one:

- **The decoder is allocated once.** The audio library normally frees and reallocates the ~30 KB MP3 decoder on every track change. With Bluetooth also using the heap, that eventually fails. `PersistentMP3Decoder` keeps the memory and resets the decoder in place.
- **The Bluetooth callback must never block.** `A2DPStream` creates its buffer with a blocking read. When the buffer runs empty, the Bluetooth task stalls and the next track stutters. The read wait is set to 0, so an empty buffer produces silence instead.
- **End of file is detected directly.** The library only reports the end of a track after a 500 ms timeout, which is long enough to drain the Bluetooth buffer. The firmware checks the file itself.
- **Writes have a timeout.** By default, a write to the Bluetooth buffer waits forever. After a disconnect nothing drains the buffer, so writes are given a time limit.
- **ID3 tags are handled partly by hand.** The library's ID3v1 scanner runs over all audio data and can crash on certain byte patterns. Only ID3v2 goes through the library; the ID3v1 artist is read directly from the last 128 bytes of the file.


## Project structure

```
src/
  main.cpp            The player firmware
  decode_test.cpp     Lecture 5 benchmark: MP3 header parsing and decode speed (not called by the player)
  debounce.cpp/.h     Debounced button input (lecture 3 exercise)
  track_filter.cpp/.h MP3 file-name filter (SD card exercise)
platformio.ini        Board, partition and display configuration
*.md, *.txt           Lab notes: hardware, display/touch, architecture, SD card, decoding
```


## Software and tested versions

| Component | Version |
|---|---|
| PlatformIO platform | espressif32 @ 6.12.0 (Arduino core 2.0.17, ESP-IDF 4.4.7) |
| Partition table | `huge_app.csv` (3 MB app) |
| [arduino-audio-tools](https://github.com/pschatzmann/arduino-audio-tools) | 1.3.0 (commit `1fe3566`) |
| [libhelix / codec-helix](https://github.com/pschatzmann/codec-helix) | 0.9.5 |
| [ESP32-A2DP](https://github.com/pschatzmann/ESP32-A2DP) | 1.8.12 |
| [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI) | 2.5.43 |
| [XPT2046_Bitbang](https://github.com/TheNitek/XPT2046_Bitbang_Arduino_Library) | 2.0.1 |

> **Note:** `platformio.ini` pulls the audio libraries straight from their Git repositories without a fixed version. The workarounds above depend on library internals, so if a fresh build misbehaves, pin the libraries to the versions in this table.

## Acknowledgments

Built on Phil Schatzmann's [arduino-audio-tools](https://github.com/pschatzmann/arduino-audio-tools), [libhelix](https://github.com/pschatzmann/codec-helix) and [ESP32-A2DP](https://github.com/pschatzmann/ESP32-A2DP) and Bodmer's [TFT_eSPI](https://github.com/Bodmer/TFT_eSPI).
