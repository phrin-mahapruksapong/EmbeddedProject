// Servo test: continuous-rotation MG90S on GPIO7
#include <ESP32Servo.h>
Servo s;
void setup() {
  Serial.begin(115200);
  s.setPeriodHertz(50);
  s.attach(10, 500, 2400);
}
void step(int us, const char *what) {
  Serial.printf("%d us -> %s\n", us, what);
  s.writeMicroseconds(us);
  delay(2000);
}
void loop() {
  step(1500, "STOP");
  step(1200, "turn one way (fast)");
  step(1500, "STOP");
  step(1800, "turn the other way (fast)");
  step(1500, "STOP");
  step(1400, "turn one way (slow)");
}