#include <Arduino.h>
#include <WiFi.h>
#include <cstring>
#include <esp32-hal-psram.h>

#include "AudioPlayer.hpp"
#include "BoardPins.hpp"
#include "CameraManager.hpp"
#include "GeminiClient.hpp"
#include "LedController.hpp"
#include "PreviewServer.hpp"
#include "Secrets.hpp"
#include "TtsClient.hpp"

namespace {
constexpr unsigned long kDebounceMs = 30;
} // namespace

LedController gLamp(BoardPins::LED_CTRL);
CameraManager gCamera;
AudioPlayer gAudio;
GeminiClient gGemini(Secrets::GEMINI_API_KEY);
TtsClient gTts(Secrets::GOOGLE_API_KEY);
PreviewServer gPreview;

bool gLastBtn1Raw = false;
bool gLastBtn1Stable = false;
unsigned long gLastBtn1ChangeMs = 0;

void runScanAndRead() {
  Serial.println("\n--- Starte Scan-Vorgang ---");
  gAudio.playTestTone(880.0f, 120, 0.15f); // Kurzer Start-Piepton

  // 1. Kamera zuerst bei ausgeschalteter Lampe starten (stabilere Spannung auf +5V/+3.3V!)
  if (!gCamera.begin()) {
    gCamera.sleep();
    Serial.println("FEHLER: Kamera konnte nicht gestartet werden.");
    gAudio.playTestTone(220.0f, 300, 0.2f);
    return;
  }

  // 2. Erst jetzt Lampe an, kurz warten und Foto aufnehmen
  gLamp.on();
  delay(200);

  camera_fb_t *fb = gCamera.captureJpeg(2);
  gLamp.off(); // Lampe sofort wieder aus

  if (fb == nullptr) {
    gCamera.sleep();
    Serial.println("FEHLER: Foto fehlgeschlagen.");
    return;
  }

  Serial.printf("Foto aufgenommen: %u Bytes JPEG\n",
                static_cast<unsigned>(fb->len));
  gPreview.setLastPhoto(fb->buf, fb->len);
  gPreview.setLastText("Wird von Gemini ausgelesen...");

  // JPEG kurz in den PSRAM kopieren und Kamera SOFORT schlafen legen
  // (gibt internen SRAM fuer den HTTPS/TLS-Aufbau zu Gemini frei!)
  const size_t jpegLen = fb->len;
  uint8_t *jpegCopy = static_cast<uint8_t *>(ps_malloc(jpegLen));
  if (jpegCopy != nullptr) {
    std::memcpy(jpegCopy, fb->buf, jpegLen);
  }
  gCamera.releaseFrame(fb);
  gCamera.sleep();

  if (jpegCopy == nullptr) {
    Serial.println("FEHLER: Kein PSRAM fuer JPEG-Kopie.");
    return;
  }

  Serial.printf("FreeHeap vor Gemini: %lu Bytes (WiFi=%d)\n",
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<int>(WiFi.status()));

  // 3. An Gemini schicken
  String text;
  const bool ocrOk = gGemini.readTextFromJpeg(jpegCopy, jpegLen, text);
  free(jpegCopy);

  if (!ocrOk) {
    gPreview.setLastText("FEHLER: Gemini-Auslesung fehlgeschlagen.");
    Serial.println("FEHLER: Gemini-Auslesung fehlgeschlagen.");
    gAudio.playTestTone(220.0f, 300, 0.2f);
    return;
  }

  gPreview.setLastText(text);
  Serial.print("Erkannter Text: ");
  Serial.println(text);

  // 4. An Google TTS schicken & vorlesen
  if (gTts.speak(text.c_str(), gAudio)) {
    Serial.println("Vorlesen fertig!");
  } else {
    Serial.println("FEHLER: TTS-Ausgabe fehlgeschlagen.");
  }
}

void setup() {
  Serial.begin(115200);
  const unsigned long startMs = millis();
  while (!Serial && millis() - startMs < 4000) {
    delay(10);
  }

  gLamp.begin();
  gCamera.sleep(); // Kamera bleibt im Standby kalt
  pinMode(BoardPins::BTN_1, INPUT_PULLUP);

  if (!gAudio.begin(16000)) {
    Serial.println("FEHLER: AudioPlayer konnte nicht gestartet werden!");
  }
  gAudio.setVolume(0.35f);

  WiFi.begin(Secrets::WIFI_SSID, Secrets::WIFI_PASSWORD);
  Serial.print("Verbinde mit WLAN");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nBereit! Druecke BTN_1 zum Scannen und Vorlesen.");
  if (gPreview.begin(80)) {
    Serial.print("Foto-Vorschau im Browser: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/");
  }
}

void loop() {
  const unsigned long now = millis();
  const bool rawPressed = (digitalRead(BoardPins::BTN_1) == LOW);

  if (rawPressed != gLastBtn1Raw) {
    gLastBtn1Raw = rawPressed;
    gLastBtn1ChangeMs = now;
  }

  if ((now - gLastBtn1ChangeMs) >= kDebounceMs &&
      rawPressed != gLastBtn1Stable) {
    gLastBtn1Stable = rawPressed;
    if (gLastBtn1Stable) {
      runScanAndRead();
    }
  }

  delay(10);
}
