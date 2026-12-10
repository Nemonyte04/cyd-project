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