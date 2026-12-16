#include "AudioPlayer.hpp"
#include <Arduino.h>

AudioPlayer audio;

void setup() {
  Serial.begin(115200);
  delay(2000);

  Serial.println("=== pi-blind-reader Audio-Test ===");

  if (audio.begin(16000)) {
    Serial.println("I2S initialisiert, spiele 440-Hz-Testton...");
    audio.playTestTone(440.0f, 600, 0.05f);
    Serial.println("Testton fertig.");
  } else {
    Serial.println("FEHLER: I2S konnte nicht initialisiert werden!");
  }
}

void loop() { delay(2000); }