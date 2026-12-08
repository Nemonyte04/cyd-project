#include <Arduino.h>
#include <cstdint>

constexpr uint8_t RED_LED_PIN = 4;
constexpr uint8_t GREEN_LED_PIN = 16;
constexpr uint8_t BLUE_LED_PIN = 17;

void setup() {
  // put your setup code here, to run once:
  Serial.begin(115200);
  delay(1000);

  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(BLUE_LED_PIN, OUTPUT);
  pinMode(GREEN_LED_PIN, OUTPUT);
  delay(2000);
}
 // Low is on, high is off
void loop() {

  digitalWrite(RED_LED_PIN, LOW);
  digitalWrite(BLUE_LED_PIN, HIGH);
  digitalWrite(GREEN_LED_PIN, HIGH);
  Serial.printf("%lu ms: red\n", millis());
  delay(2000);

  digitalWrite(BLUE_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, HIGH);
  digitalWrite(GREEN_LED_PIN, HIGH);
  Serial.printf("%lu ms: blue\n", millis());

  delay(2000);

  digitalWrite(GREEN_LED_PIN, LOW);
  digitalWrite(RED_LED_PIN, HIGH);
  digitalWrite(BLUE_LED_PIN, HIGH);
  Serial.printf("%lu ms: green\n", millis());
  delay(2000);


  // put your main code here, to run repeatedly:
}

