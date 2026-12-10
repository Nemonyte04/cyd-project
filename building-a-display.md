Step 1:

Record the gpio for green. Set the pinmode to output.
Digital write it to low. Then high, then wait for 500 ms. Also every 20 ms, read the touch, and draw a face under the finger. We also need the time per touch.getTouch(). 

Output = 617 micro seconda for touch.getTOuch() call;
Led blinking, touch being recorded.

Code: 
#include <Arduino.h>
#include <TFT_eSPI.h>              // display library
#include <XPT2046_Bitbang.h>       // touch library
#include <chrono>
#include <cstdint>

constexpr uint8_t TOUCH_MOSI = 32;
constexpr uint8_t TOUCH_MISO = 39;
constexpr uint8_t TOUCH_CLK  = 25;
constexpr uint8_t TOUCH_CS   = 33;
uint32_t start;
uint32_t start_touch;
bool ledOn = false;
TFT_eSPI tft = TFT_eSPI();                                   // the display object
XPT2046_Bitbang touch(TOUCH_MOSI, TOUCH_MISO, TOUCH_CLK, TOUCH_CS);  // the touch object
const int GREEN_LED = 16;
void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();            // reset the display chip and send its start-up commands
  tft.setRotation(1);    // landscape: 320 wide, 240 tall
  touch.begin();         // set up the touch pins
  pinMode(GREEN_LED, OUTPUT);
  start = millis();
  start_touch = millis();
  digitalWrite(GREEN_LED, HIGH);
  uint32_t i = micros();
  TouchPoint p = touch.getTouch();
  uint32_t f = micros();
  Serial.println(f - i);
}

void loop() {
  uint32_t now = millis();
  if (now - start >= 500){
    ledOn = !ledOn;
    digitalWrite(GREEN_LED, ledOn ? LOW : HIGH);
    start = now;
  } 
  uint32_t now_touch = millis();
  if (now_touch - start_touch > 20){
    TouchPoint p = touch.getTouch();
    if (p.zRaw > 400){
      tft.drawCircle(p.x, p.y, 10, 1);
    }
    start_touch = now_touch;
  }
}

2: 
