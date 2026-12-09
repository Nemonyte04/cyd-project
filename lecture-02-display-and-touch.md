# Lecture 2 notes: display and touch

Milestone M2 reached. Steps 1 to 6 completed and verified on the board. Recorded 2026-12-09.

Each step below keeps your original code and serial output as written, followed by notes. Refined versions of a few snippets are labeled as such and sit next to the originals.

## Results at a glance

| Step | Task | Result |
|---|---|---|
| 1 | Install libraries, build | Builds. Touch library names `begin()`, `getTouch()`, `TouchPoint`, `.x`, `.y`, `.zRaw` compile and work as published. |
| 2 | Hello text | White text on black, correct orientation. `tft.width()` = 320, `tft.height()` = 240 |
| 3 | Time a full-screen fill | 31 ms, identical on three runs |
| 4 | Read touch | Works with a pressure threshold. Corner values recorded below. |
| 5 | Bitmap under finger | Works after fixing the centering formula |
| 6 | Clear button | Works. Touching the button wipes the screen and the button is redrawn. |

## Step 2: Hello text

- Driver flag and any inversion or color-order change that was needed: **TODO, fill in from your `platformio.ini`** (the lecture's default was `ILI9341_2_DRIVER`).
- Rotation 1 gives landscape, 320 wide and 240 tall. Origin (0, 0) is top-left, x increases to the right, y increases downward.
- `drawString` uses the current text colors. TFT_eSPI's defaults are white text on a black background, so a label drawn on a white screen appears as a black box with white letters. This is intentional for the Clear button and reads clearly.

Code:

```cpp
#include <Arduino.h>
#include <TFT_eSPI.h>              // display library
#include <XPT2046_Bitbang.h>       // touch library

constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;

TFT_eSPI tft = TFT_eSPI();                                   // the display object
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);  // the touch object

void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();            // reset the display chip and send its start-up commands
  tft.setRotation(1);    // landscape: 320 wide, 240 tall
  touch.begin();         // set up the touch pins
  tft.fillScreen(0);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Hello CYD", 0,0,2);
  
  Serial.println(tft.width());
  Serial.println(tft.height());
}

void loop() {
}
```

Serial output (width, height):

```
320
240
```

## Step 3: Time a full-screen fill

| Quantity | Value |
|---|---|
| Data sent for 320 x 240 pixels at 16 bits | 153,600 bytes |
| SPI clock | 40 MHz, so 5 MB/s |
| Calculated time | 153,600 / 5,000,000 = 30.7 ms |
| Measured | 31 ms (three runs) |

The measurement matches the calculation, so the library is sending at full SPI speed and the bus is the limit, not the CPU.

The printed value `4294967265` came from `start - millis()` computed in an unsigned 32-bit integer. The true result is -31, which wraps around: 2^32 - 31 = 4,294,967,265. The correct form is `now - start`.

Code (original):

```cpp
#include <Arduino.h>
#include <TFT_eSPI.h>              // display library
#include <XPT2046_Bitbang.h>       // touch library
#include <chrono>
#include <cstdint>

constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;

TFT_eSPI tft = TFT_eSPI();                                   // the display object
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);  // the touch object

void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();            // reset the display chip and send its start-up commands
  tft.setRotation(1);    // landscape: 320 wide, 240 tall
  touch.begin();         // set up the touch pins
  uint32_t start = millis();
  tft.fillScreen(TFT_WHITE);
  Serial.println(start - millis());
  delay(500);
  uint32_t start1 = millis();
  tft.fillScreen(TFT_WHITE);
  Serial.println(start1 - millis());
  delay(500);
  uint32_t start2 = millis();
  tft.fillScreen(TFT_WHITE);
  Serial.println(start2 - millis());
  delay(500);
  tft.fillScreen(0);
}

void loop() {
}
```

Serial output:

```
4294967265
4294967265
4294967265
```

Refined snippet (correct subtraction order):

```cpp
uint32_t t0 = millis();
tft.fillScreen(TFT_WHITE);
uint32_t elapsed = millis() - t0;   // 31
```

## Step 4: Read touch

- Pins: MOSI 32, MISO 39, CLK 25, CS 33 (software SPI through the library).
- The library already returns landscape pixel-like coordinates: x increases left to right, y increases top to bottom.
- First run, with the condition `p.zRaw > 0`: no touch read x = 0, y about 116 (occasionally 181), z between 100 and 149. The condition was always true, so the readings printed constantly.

Pressure (z):

| Condition | z |
|---|---|
| No touch (noise) | 100 to 149 |
| Light or edge touches | 221 to 486 |
| Firm touches | 735 to 2500 |

Thresholds used: 150 for printing, 400 for the button, 600 for drawing. Use one named constant (`TOUCH_MIN_PRESSURE`) instead. Edge taps read as low as 221, so 400 can miss light taps. If controls feel unresponsive, lower the constant to about 250. Noise tops out near 150, so anything above that is safe.

Corner readings (x, y):

| Corner | Readings |
|---|---|
| Top left | x 15 to 19, y 20 to 30 |
| Top right | x 287 to 291, y 21 to 23 |
| Bottom left | x 15 to 27, y 226 |
| Bottom right | x 290 to 291, y 227 to 230 |

One outlier, (69, 30) at z = 936, was ignored.

The reported range is x about 15 to 291 and y about 20 to 230. The screen is 320 x 240. A finger cannot land on the very edge, but the right-hand margin (about 28 pixels) is larger than the left (about 15), which may be an offset in the library's built-in calibration. Keep controls at least 30 pixels from the right edge until this is checked.

Code (original, with threshold 150). The closing brace of `loop()` was missing in the pasted notes, so it is added here:

```cpp
#include <Arduino.h>
#include <TFT_eSPI.h>              // display library
#include <XPT2046_Bitbang.h>       // touch library
#include <chrono>
#include <cstdint>

constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;

TFT_eSPI tft = TFT_eSPI();                                   // the display object
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);  // the touch object

void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();            // reset the display chip and send its start-up commands
  tft.setRotation(1);    // landscape: 320 wide, 240 tall
  touch.begin();         // set up the touch pins

}

void loop() {
  TouchPoint p = touch.getTouch();
  if (p.zRaw > 150){
    Serial.print(p.x);
    Serial.print(", ");
    Serial.print(p.y);
    Serial.print(", ");
    Serial.println(p.zRaw);
    delay(100);
  }
}
```

Serial output (x, y, pressure):

```
19, 30, 1111
18, 29, 2092
18, 29, 2132
69, 30, 936
287, 21, 277
27, 226, 975
290, 228, 1087
15, 20, 1098
15, 21, 2077
291, 21, 221
290, 23, 486
291, 227, 735
291, 228, 1518
291, 230, 1380
15, 226, 1135
15, 226, 2500
```

## Step 5: Bitmap under the finger

Working after debugging. The final version of the step 5 code was not in the notes. **TODO: paste your final step 5 code here.** The smiley array is the same as in step 6.

Debugging record. Touch order: top left, top right, bottom right, bottom left. The original line was `drawBitmap((p.x - 30)/2, (p.y - 64)/2, ...)`:

| Touch | Reading (x, y) | Drawn at (x, y) | Image appeared at |
|---|---|---|---|
| Top left | 51, 47 | 10, -8 | Top left |
| Top right | 279, 53 | 124, -5 | Top center |
| Bottom right | 276, 204 | 123, 70 | Center |
| Bottom left | 43, 208 | 6, 72 | Center left |

The `/2` halved both coordinates, so every touch landed in the top-left quadrant. To center an image on the finger, subtract half the **size** from the finger position:

```cpp
tft.drawBitmap(p.x - W / 2, p.y - H / 2, smiley, W, H, TFT_BLACK, TFT_WHITE);
```

Bitmap facts:

- `drawBitmap(x, y, bitmap, width, height, fg, bg)`. x and y are the **top-left** corner. Width comes before height. The 7-argument form paints both colors.
- One bit per pixel, leftmost pixel in the highest bit, each row padded to whole bytes. A 30-pixel row takes 4 bytes. The 30 x 64 face is 64 rows x 4 bytes = 256 bytes.
- The face occupies rows 16 to 47 only. Trimming the blank rows gives 30 x 32 and 128 bytes.

## Step 6: Clear button

- A touch counts as a button press when the pressure passes the threshold and the position falls inside the rectangle (250, 20) to (300, 50).
- The first attempt used `p.x >> 250` and `p.x << 300`. Those are bit shifts, not comparisons. The working version uses `>` and `<`.
- `delay(400)` after a clear stops one press from triggering repeatedly, but it blocks the loop. Lecture 3 replaces it.

Code (final, as written):

```cpp
#include <Arduino.h>
#include <TFT_eSPI.h>              // display library
#include <XPT2046_Bitbang.h>       // touch library
#include <chrono>
#include <cstdint>

constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;
const uint8_t smiley[] PROGMEM = {
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,

    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,

    // Eyes
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,
    0x03, 0xF0, 0x3F, 0x00,

    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,

    // Mouth corners
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,
    0xFC, 0x00, 0x00, 0xFC,

    // Bottom of mouth
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,
    0x03, 0xFF, 0xFF, 0x00,

    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,

    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00
};

TFT_eSPI tft = TFT_eSPI();                                   // the display object
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);  // the touch object

void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();            // reset the display chip and send its start-up commands
  tft.setRotation(1);    // landscape: 320 wide, 240 tall
  touch.begin();         // set up the touch pins
  tft.drawRect(250, 20, 50, 30, TFT_BLACK);
  tft.drawString("CLEAR", 255, 25, 2);
  
}

void loop() {

  TouchPoint p = touch.getTouch();
  if (p.zRaw > 400 && p.x > 250 && p.x < 300 && p.y > 20 && p.y< 50){
    tft.fillScreen(TFT_WHITE);
    delay(400);
    tft.drawRect(250, 20, 50, 30, TFT_BLACK);
    tft.drawString("CLEAR", 255, 25, 2);
  } 
}
```

Refined snippet (the button's position defined once, used by both the drawing and the test):

```cpp
constexpr int BTN_X = 250, BTN_Y = 20, BTN_W = 50, BTN_H = 30;
constexpr int TOUCH_MIN_PRESSURE = 400;

bool inButton = p.zRaw > TOUCH_MIN_PRESSURE
             && p.x >= BTN_X && p.x < BTN_X + BTN_W
             && p.y >= BTN_Y && p.y < BTN_Y + BTN_H;
```

## Mistakes and lessons

| Mistake | Lesson |
|---|---|
| `start - millis()` printed 4294967265 | Unsigned integers wrap instead of going negative. Subtract as `now - start`. |
| `if (p.zRaw > 0)` always true | Real readings are never exactly zero. Measure the noise and choose a threshold above it. |
| `p.x >> 250` as a comparison | `>>` and `<<` are bit shifts. Comparisons are `>`, `<`, `>=`, `<=`. |
| `(p.x - W) / 2` for centering | Halve the size, not the position: `p.x - W / 2`. |
| Raw values assumed to be pixels | Verified by measurement: this library returns pixel-like values, but with edge margins. |

## Open items for Lecture 3

- `delay()` blocks the loop (the 400 ms pause after Clear). Replace with `millis()` timing.
- Remove the unused `#include <chrono>` and `#include <cstdint>`.
- Fill the screen white at the end of `setup()`, before drawing the button, so the first frame is known.
- Merge the drawing program and the Clear program into one structure.
- The 1-bit framebuffer test moves to Lecture 3.

## Answers to the lecture questions

**1. Why can a full-screen redraw not be faster than about 31 ms at 40 MHz?**
The display needs 153,600 bytes for a full frame, and SPI moves one bit per clock cycle. At 40 MHz that is 5 MB/s, so the transfer takes 153,600 / 5,000,000 = 30.7 ms. The SPI peripheral shifts the bits out at a fixed rate, so a faster CPU cannot shorten the transfer. Only a higher SPI clock or fewer bytes (updating just the changed region) reduces it. The measured 31 ms confirms the bus is the limit.

**2. What is the difference between a command byte and a data byte, and which wire says which?**
A command byte tells the ILI9341 what to do, for example 0x2A (set column range) or 0x2C (start writing pixels). A data byte carries values for the preceding command, such as coordinates or pixel colors. The DC wire (GPIO 2) distinguishes them: low means command, high means data. The ESP32 sets it before each byte. It is a plain GPIO, not part of SPI.

**3. Why can the raw touch numbers not be used directly as pixel positions?**
The XPT2046 reports 12-bit converter readings (0 to 4095) of voltage on the touch layer. They are in the panel's own units and range, which differ per panel and mounting, and they do not follow the display's rotation, so axes can be swapped or reversed. Mapping them to pixels needs a linear scale from calibration: `(raw - raw_min) * width / (raw_max - raw_min)`. On this board the library does that conversion internally, and the output matched the screen orientation, but the edge readings (x 15 to 291, y 20 to 230) show the mapping is not exact at the borders.

## Facts to copy into hardware.md

- Display bus: HSPI at 40 MHz. Full-screen fill: 31 ms.
- Touch: software SPI, pins 32, 39, 25, 33. Pressure noise 100 to 149. Working threshold 400 (consider 250).
- Touch coordinate range: x 15 to 291, y 20 to 230 at the corners.
- Library versions from `pio pkg list`: **TODO**.
- Display driver flag and inversion setting: **TODO**.
- USB connector type(s): **TODO** (still open from Assignment 1).
