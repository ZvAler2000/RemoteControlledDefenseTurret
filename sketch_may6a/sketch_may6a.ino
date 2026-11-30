#include <ESP32Servo.h>

Servo myServo;

void setup() {
  // put your setup code here, to run once:
  myServo.attach(18);
  myServo.write(0);
}

void loop() {
  // put your main code here, to run repeatedly:

}
