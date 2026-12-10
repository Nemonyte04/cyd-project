# Lecture 3 notes: architecture, timing, and state

Recorded 2026-12-09. Items marked **TODO** were not reported yet and need your input before this is final.

## Results at a glance

| Step | Task | Result |
|---|---|---|
| 1 | Non-blocking timing | **TODO**: passes per second, touch read time (us) |
| 2 | Debounce module | Works. 10 debounced events for 5 presses and releases, 12 raw transitions. Slide switch test pending. |
| 3 | Screens (state machine) | Code written. **TODO**: confirm the five checks pass. |
| 4 | Hold | Code written. **TODO**: confirm the hold check passes with the BOOT button. |
| 5 | Redraw cost and 1-bit framebuffer | Measured. Direct draw 43.3 ms, sprite draw 14.7 ms plus push 42.6 ms, 16-bit sprite fails. |

## Concepts

- **Blocking.** `delay()` suspends `loopTask`, so nothing in `loop()` runs during it. The CPU is not spinning, and other tasks (such as Bluetooth) keep running. Replacement: store a timestamp and compare it on each pass, `if (now - last >= interval)`.
- **Level and edge.** A level is the current state. An edge is the pass where the state changes, found by comparing with the previous pass's value. Actions respond to edges.
- **Debouncing.** Accept a new level only after the raw reading has stayed unchanged for the debounce time. Each raw change restarts the clock. The cost is a response delay of about the debounce time.
- **State machine.** One variable (`screen`) holds the current state. Each event is handled by a `switch` on that state. `draw()` also switches on it. Drawing only happens when `needsRedraw` is set.
- **Hold.** A flag separate from `screen`, because it can switch on during any screen and must return to the same one.

### Where data lives in RAM

| Kind | Allocated | Freed | Examples |
|---|---|---|---|
| Static | At link time, fixed address | Never | `tft`, `TRACKS`, `selected`, the `spr` object |
| Stack | Automatically on function call | Automatically on return | `now`, `p`, `t0`, `row` |
| Heap | By request with `malloc` or `new` | When the code frees it | The sprite's pixel buffer |

- The stack is a fixed-size region per task (8,192 bytes for `loopTask`). Each call places a frame with locals, arguments, and the return address. Overflow usually ends in a reset with an error message. Large buffers belong on the heap.
- Free heap is the total of all free blocks. The largest block is the biggest single contiguous free block, which is the largest allocation that can succeed. The ESP32's SRAM is split into separate regions, and a block cannot cross regions, so the two numbers differ.

## Step 1: Non-blocking timing

**TODO**: paste your code and the two measurements.

- Passes of `loop()` per second: **TODO**
- Duration of one `touch.getTouch()` call: **TODO** us

## Step 2: The debounce module

Files: `src/debounce.h`, `src/debounce.cpp`, `src/main.cpp`.

`debounce.h` (as given in the lecture):

```cpp
#pragma once                     // paste this header at most once per file
#include <Arduino.h>

class DebouncedInput {
 public:
  DebouncedInput(uint8_t pin, uint32_t debounceMs);   // constructor: stores settings
  void begin();                  // configures the pin (hardware work goes here)
  void update();                 // call once per loop() pass
  bool isLow() const;            // stable level is LOW, i.e. switch on
  bool changed() const;          // true for the one pass after a stable change

 private:
  uint8_t  pin_;
  uint32_t debounceMs_;
  bool     rawLast_;             // most recent raw reading
  bool     stable_;              // accepted level
  bool     changed_;             // set by update(), cleared on the next update()
  uint32_t tChange_;             // time of the last raw change
};
```

`debounce.cpp` (final). Your version had two typos, `debouncMs` and `ture`, which are corrected here:

```cpp
#include "debounce.h"

DebouncedInput::DebouncedInput(uint8_t pin, uint32_t debounceMs)
    : pin_(pin), debounceMs_(debounceMs),
      rawLast_(true), stable_(true), changed_(false), tChange_(0) {}   // initializer list

void DebouncedInput::begin() {
  pinMode(pin_, INPUT_PULLUP);
  rawLast_ = stable_ = digitalRead(pin_);    // start from the real level
}

void DebouncedInput::update() {
    changed_ = false;
    bool raw = digitalRead(pin_);     // read once, so every comparison uses the same value
    uint32_t now = millis();
    if ( raw != rawLast_){
        rawLast_ = raw;
        tChange_ = now;
    }
    else if ( now - tChange_ > debounceMs_ && raw != stable_)
    {
        stable_ = raw;
        changed_ = true;
    }
}

bool DebouncedInput::isLow() const  { return !stable_; }   // LOW (false) means switch on
bool DebouncedInput::changed() const { return changed_; }
```

How `update()` works, for a press with bounce at t = 100 ms (debounce time 30 ms, pin starts HIGH):

| Time (ms) | Raw | Action |
|---|---|---|
| 100 | LOW | Differs from `rawLast_`: remember it, `tChange_ = 100` |
| 102 | HIGH | Differs: `tChange_ = 102` |
| 105 | LOW | Differs: `tChange_ = 105` |
| 107 | HIGH | Differs: `tChange_ = 107` |
| 111 | LOW | Differs: `tChange_ = 111`, then stays LOW |
| 112 to 141 | LOW | Same as `rawLast_`, 30 ms or less since the last change: nothing |
| 142 | LOW | More than 30 ms since `tChange_` and LOW differs from `stable_`: `stable_ = LOW`, `changed_ = true` |

The test program (BOOT button on GPIO 0), as run:

```cpp
#include <Arduino.h>
#include "debounce.h"

constexpr uint8_t PIN_HOLD = 0;                // BOOT button for now; change to 27 for the slide switch

DebouncedInput holdSwitch(PIN_HOLD, 30);       // 30 ms debounce time

bool rawPrev = true;                           // pin level on the previous pass (HIGH = released)
unsigned long rawCount = 0;                    // every raw change of the pin, including bounces
unsigned long debouncedCount = 0;              // only changes the class accepted

void setup() {
  Serial.begin(115200);
  delay(500);
  holdSwitch.begin();                          // sets INPUT_PULLUP and reads the starting level
  rawPrev = digitalRead(PIN_HOLD);             // start the raw counter from the real level
  Serial.println("Ready. Press and release the BOOT button.");
}

void loop() {
  // Part 1: raw measurement. This is not part of the class.
  bool raw = digitalRead(PIN_HOLD);
  if (raw != rawPrev) {                        // differs from the previous pass: one raw transition
    rawCount++;
    rawPrev = raw;                             // remember it, or the same change is counted every pass
  }

  // Part 2: the debounced input.
  holdSwitch.update();                         // must be called on every pass
  if (holdSwitch.changed()) {                  // true for exactly one pass after an accepted change
    debouncedCount++;
    Serial.printf("%s | debounced events: %lu | raw transitions: %lu\n",
                  holdSwitch.isLow() ? "pressed " : "released",
                  debouncedCount, rawCount);
  }
}
```

Serial output (five presses and releases):

```
pressed  | debounced events: 1 | raw transitions: 3
released | debounced events: 2 | raw transitions: 4
pressed  | debounced events: 3 | raw transitions: 5
released | debounced events: 4 | raw transitions: 6
pressed  | debounced events: 5 | raw transitions: 7
released | debounced events: 6 | raw transitions: 8
pressed  | debounced events: 7 | raw transitions: 9
released | debounced events: 8 | raw transitions: 10
pressed  | debounced events: 9 | raw transitions: 11
released | debounced events: 10 | raw transitions: 12
```

Observations:

- Exactly 10 debounced events, alternating pressed and released. The debouncer is correct.
- Raw transitions: 12. The first press added 3 raw transitions (LOW, HIGH, LOW, so one bounce). The other nine changes added exactly 1 each.
- This BOOT button bounced in one of ten changes. One sample cannot show why. Without debouncing, that press would have counted as three events.
- A bounce shorter than one pass of `loop()` would not be seen. That is a small possibility.
- The slide switch is a different mechanism. **TODO**: repeat the test on GPIO 27 when it is wired, and record both counts.

## Step 3: Screens

Layout, landscape 320 x 240: title at the top, five rows of 36 px starting at y = 40, selected row drawn inverted. Now Playing has a Back button (top left) and a Play/Pause button (center).

Key points:

- Taps act on the touch edge (`touchIsDown && !touchWasDown`), checked every 20 ms. `touchWasDown` is assigned `touchIsDown` on every reading, so it returns to `false` when the finger lifts. No separate reset is needed.
- `y >= LIST_TOP` is checked before dividing by `ROW_H`. A tap above the list would otherwise give a small negative quotient, which C++ truncates toward zero, so it would select row 0.
- `selected = -1` means no track chosen yet.
- A third screen means: a new value in `enum class Screen`, a drawing function, a case in `draw()`, and a case in `handleTap()`.

Checks (**TODO**: confirm each on the board):

- [ ] List shows five rows, none highlighted
- [ ] Tapping a row opens Now Playing with that track's name
- [ ] Play toggles to Pause and back, and resting a finger on it does not repeat
- [ ] Back returns to the list with the track highlighted
- [ ] Taps outside any row or button do nothing

## Step 4: Hold

- `hold` is a flag. `setHold(on)` sets it and switches the backlight (`TFT_BL`, GPIO 21) with `digitalWrite`.
- The display chip keeps the picture in its own memory, so nothing is redrawn when the backlight returns.
- Taps are ignored while `hold` is true. `touchWasDown` is still updated, so a finger resting on the screen when hold ends is not counted as a new tap.
- `setHold(holdSwitch.isLow())` in `setup()` covers a switch that is already on at power-up.
- With the BOOT button, hold lasts only while it is pressed. Never hold BOOT during a reset, because that enters download mode.
- **TODO**: confirm the check. While holding BOOT the screen is dark and touches do nothing. After release the screen returns on the same screen.

## Steps 3 to 5: final `main.cpp`

```cpp
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <XPT2046_Bitbang.h>
#include "debounce.h"                          // STEP 4

// ---------- hardware ----------
constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;
constexpr int      TOUCH_MIN_PRESSURE = 400;
constexpr uint32_t TOUCH_INTERVAL_MS  = 20;

constexpr uint8_t  PIN_HOLD    = 0;            // STEP 4: BOOT button for now; change to 27 for the slide switch
constexpr uint32_t DEBOUNCE_MS = 30;           // STEP 4
constexpr uint8_t  BL_ON  = HIGH;              // STEP 4: backlight levels
constexpr uint8_t  BL_OFF = LOW;

// ---------- colors (monotone) ----------
constexpr uint16_t UI_BG = TFT_WHITE;
constexpr uint16_t UI_FG = TFT_BLACK;

// ---------- layout, landscape 320 x 240 ----------
constexpr int LIST_TOP = 40;
constexpr int ROW_H    = 36;
constexpr int BACK_X = 10,  BACK_Y = 10,  BACK_W = 80,  BACK_H = 34;
constexpr int PLAY_X = 100, PLAY_Y = 150, PLAY_W = 120, PLAY_H = 50;

// ---------- fake data ----------
const char* const TRACKS[] = {"Track 1", "Track 2", "Track 3", "Track 4", "Track 5"};
constexpr int NUM_TRACKS = 5;

// ---------- application state ----------
enum class Screen { List, NowPlaying };
Screen screen = Screen::List;
int  selected = -1;
bool playing = false;
bool needsRedraw = true;
bool hold = false;                             // STEP 4: true while the hold switch is on

// ---------- objects ----------
TFT_eSPI tft = TFT_eSPI();
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);
DebouncedInput holdSwitch(PIN_HOLD, DEBOUNCE_MS);   // STEP 4
TFT_eSprite spr = TFT_eSprite(&tft);                // STEP 5: off-screen buffer, no memory until createSprite()
bool touchWasDown = false;
uint32_t lastTouchMs = 0;

// ---------- helpers ----------
bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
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
  for (int i = 0; i < NUM_TRACKS; i++) {
    int top = LIST_TOP + i * ROW_H;
    if (i == selected) {
      tft.fillRect(0, top, tft.width(), ROW_H, UI_FG);
      tft.setTextColor(UI_BG, UI_FG);
    } else {
      tft.setTextColor(UI_FG, UI_BG);
    }
    tft.drawString(TRACKS[i], 12, top + 5, 4);
    tft.drawFastHLine(0, top + ROW_H - 1, tft.width(), UI_FG);
  }
}

void drawNowPlaying() {
  tft.setTextDatum(TL_DATUM);
  tft.setTextColor(UI_FG, UI_BG);
  tft.drawString("Now playing", 10, 70, 2);
  tft.drawString(TRACKS[selected], 10, 95, 4);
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

// ---------- STEP 5: the same list screen, drawn into the 1-bit sprite ----------
// In a 1-bit sprite the only colors are 0 and 1. Here 0 = background, 1 = foreground.
void drawListSprite() {
  spr.setTextDatum(TL_DATUM);
  spr.fillSprite(0);
  spr.setTextColor(1, 0);
  spr.drawString("Music", 10, 8, 4);
  for (int i = 0; i < NUM_TRACKS; i++) {
    int top = LIST_TOP + i * ROW_H;
    if (i == selected) {
      spr.fillRect(0, top, 320, ROW_H, 1);
      spr.setTextColor(0, 1);
    } else {
      spr.setTextColor(1, 0);
    }
    spr.drawString(TRACKS[i], 12, top + 5, 4);
    spr.drawFastHLine(0, top + ROW_H - 1, 320, 1);
  }
}

void runFramebufferTest() {                    // STEP 5: call once from setup(), then comment the call out
  int savedSelected = selected;
  selected = 2;                                // so the inverted row is drawn in both versions

  // A. Direct drawing to the display
  unsigned long t0 = micros();
  draw();                                      // fillScreen + list, sent over SPI as it goes
  unsigned long directUs = micros() - t0;
  Serial.printf("direct draw:        %lu us\n", directUs);

  // B. 1-bit sprite
  Serial.printf("heap before:        free %u, largest block %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  spr.setColorDepth(1);                        // one bit per pixel
  void* mem = spr.createSprite(320, 240);      // returns a pointer; nullptr means the allocation failed
  Serial.printf("heap after 1-bit:   free %u, largest block %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  if (mem == nullptr) {
    Serial.println("1-bit sprite allocation FAILED");
  } else {
    spr.setBitmapColor(TFT_BLACK, TFT_WHITE);  // when pushed: bit 1 -> black, bit 0 -> white
    t0 = micros();
    drawListSprite();                          // memory writes only, no SPI
    unsigned long spriteDrawUs = micros() - t0;
    t0 = micros();
    spr.pushSprite(0, 0);                      // one transfer of the whole picture over SPI
    unsigned long pushUs = micros() - t0;
    Serial.printf("sprite draw:        %lu us\n", spriteDrawUs);
    Serial.printf("sprite push:        %lu us\n", pushUs);
    spr.deleteSprite();                        // give the memory back
  }

  // C. Optional: a 16-bit sprite of the same size
  spr.setColorDepth(16);
  void* mem16 = spr.createSprite(320, 240);
  Serial.printf("16-bit sprite:      %s\n", mem16 ? "allocated" : "FAILED");
  Serial.printf("heap after 16-bit:  free %u, largest block %u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  if (mem16 != nullptr) spr.deleteSprite();

  selected = savedSelected;
  needsRedraw = true;                          // let the normal loop redraw the real screen
}

// ---------- STEP 4: hold ----------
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
        if (row < NUM_TRACKS) {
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

void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();
  tft.setRotation(1);
  touch.begin();
  holdSwitch.begin();                          // STEP 4
  setHold(holdSwitch.isLow());                 // STEP 4: the switch may already be on at boot
  runFramebufferTest();                        // STEP 5: remove after you have the numbers
}

void loop() {
  uint32_t now = millis();

  holdSwitch.update();                         // STEP 4: every pass
  if (holdSwitch.changed()) {
    setHold(holdSwitch.isLow());
  }

  if (now - lastTouchMs >= TOUCH_INTERVAL_MS) {
    lastTouchMs = now;
    TouchPoint p = touch.getTouch();
    bool touchIsDown = p.zRaw > TOUCH_MIN_PRESSURE;
    if (touchIsDown && !touchWasDown && !hold) {   // STEP 4: ignore taps while held
      handleTap(p.x, p.y);
    }
    touchWasDown = touchIsDown;                // still updated while held, so no false tap when hold ends
  }

  if (needsRedraw) {
    needsRedraw = false;
    draw();
  }
}
```

## Step 5: Redraw cost and the 1-bit framebuffer

Serial output:

```
direct draw:        43315 us
heap before:        free 350140, largest block 114676
heap after 1-bit:   free 340520, largest block 114676
sprite draw:        14702 us
sprite push:        42597 us
16-bit sprite:      FAILED
heap after 16-bit:  free 350140, largest block 114676
```

| Measurement | Value | Notes |
|---|---|---|
| Direct draw (fill + list) | 43.3 ms | Fill is about 31 ms (Lecture 2), so the list costs about 12 ms |
| Sprite draw | 14.7 ms | CPU work in RAM, no SPI |
| Sprite push | 42.6 ms | 153,600 bytes. The bus time alone is 30.7 ms. The extra is probably the CPU expanding 1-bit pixels to 16-bit color (not verified). |
| Sprite draw + push | 57.3 ms | About 14 ms slower than direct drawing for a full screen |
| 1-bit sprite memory | 9,620 bytes | 9,600 pixel bytes (320 x 240 / 8) plus 20 bytes of overhead (not verified what the overhead is) |
| 16-bit sprite | FAILED | Needs 153,600 bytes in one block. The largest block is 114,676, which is 38,924 bytes short, although 350,140 bytes are free in total. |

- Free heap and largest block returned exactly to their starting values after the 1-bit sprite was deleted, and after the failed 16-bit attempt. No memory leaked.
- The largest block did not shrink when the 1-bit sprite was created, so the 9,600 bytes came from a different, smaller block.
- **TODO**: did the sprite screen look correct, with black text on white and one inverted row? Text color behavior in a 1-bit sprite was unverified.

**Decision.** Full redraws are done directly (43 ms). A 1-bit full-screen sprite is slower (57 ms) and costs 9.6 KB of heap. Small, frequent updates should redraw only the changed region, either directly or through a small sprite. That choice is to be settled by measurement in Lecture 7. The memory cost is small, but the Bluetooth stack and decoder will take large blocks later, and the largest block is the number that limits them.

## Mistakes and lessons

| Mistake | Lesson |
|---|---|
| `update()` set `changed_` whenever the pin differed from `rawLast_`, and never updated `rawLast_`, `stable_` or `tChange_` | A debouncer needs all three, plus the clock. Without updating `rawLast_`, it reports a level, not an event. |
| Typos `being()`, `debouncMs`, `ture` | Compiler errors name the undeclared identifier. Fix the first error only. |
| `Serial.println(holdSwitch.isLow();)` | The semicolon ends the statement, so it goes after the closing parenthesis. |
| `digitalRead(pin_)` in `main.cpp` | `pin_` is a private member. Outside the class, use the constant `PIN_HOLD`. |
| Raw counter compared two reads of the same pin | A transition is a difference from the previous pass, so it needs a variable that persists between passes. |
| Mixed up raw transitions and debounced events | Raw counts every change of the pin, including bounces. Debounced counts only changes the class accepted. Raw is always at least as large. |
| Assumed free heap equals allocatable memory | Allocation needs one contiguous block. The largest block (114,676) limited the sprite, not the free total (350,140). |

## Answers to the lecture questions

**1. Why does `now - last >= interval` keep working when `millis()` wraps around, while `now >= last + interval` does not?**
`millis()` returns an unsigned 32-bit number, and unsigned arithmetic is taken modulo 2^32. The subtraction gives the correct elapsed time even if `now` has wrapped past zero. For example, with `last` = 4,294,967,290 and `now` = 10, `now - last` = 16, which is the real elapsed time. The addition `last + interval` itself wraps to a small number: 4,294,967,290 + 30 = 24. Then `now >= 24` is already true a millisecond after `last`, so the timer fires almost immediately and at the wrong time.

**2. What does a 30 ms debounce time protect against, and what does it cost?**
It protects against contact bounce: the pin level flipping several times in a few milliseconds when a switch closes or opens, which would count one press as several events. The cost is a delay of about 30 ms between the physical change and the accepted event, which is too short to notice. In my test, the BOOT button bounced in one of ten changes, and the debouncer removed it.

**3. Why is the hardware configuration of an object done in `begin()` and not in its constructor?**
Global objects are constructed before `setup()` runs, as part of program startup, before the Arduino runtime is guaranteed to be fully initialized. The order in which global objects in different files are constructed is also not defined. A call such as `pinMode` in a constructor may therefore run at an unsafe time. `begin()` is called from `setup()`, after the framework is running. I did not test what fails on this core, and the rule is to keep hardware calls out of the constructors of global objects.

## Facts to copy into hardware.md

- Heap at program start (Lecture 3 program): free 350,140 bytes, largest block 114,676 bytes.
- 1-bit full-screen sprite: 9,620 bytes of heap. 16-bit full-screen sprite: cannot be allocated (needs 153,600 contiguous bytes).
- Full-screen direct redraw: 43.3 ms. Sprite draw 14.7 ms and push 42.6 ms.
- Debounce 30 ms. BOOT button: 12 raw transitions for 10 changes.
- Touch pressure threshold used: 400. Touch read interval: 20 ms.

## Open items

- Step 1 numbers (passes per second, touch read time).
- Confirm the step 3 and step 4 checks.
- Slide switch: repeat the Step 2 test on GPIO 27, then change `PIN_HOLD` to 27 and test hold.
- Check the sprite screen's appearance.
- Comment out `runFramebufferTest();`. Unused includes and the unused `debounce` test code are gone in the final file.
- Lecture 2 notes: paste the final step 5 code.
- `hardware.md`: display driver flag and inversion setting, library versions, USB connector type.
- Commit to Git.
