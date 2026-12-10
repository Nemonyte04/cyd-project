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
