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
constexpr float kVolumeStep = 0.10f;
constexpr float kVolumeMin = 0.0f;
constexpr float kVolumeMax = 1.0f;

const char *detectTtsLanguage(const String &text) {
  const auto *bytes = reinterpret_cast<const uint8_t *>(text.c_str());
  const size_t len = text.length();
  size_t greekCount = 0;
  size_t latinCount = 0;

  for (size_t i = 0; i < len;) {
    const uint8_t b = bytes[i];
    if ((b & 0x80) == 0) {
      if ((b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z')) {
        ++latinCount;
      }
      ++i;
    } else if ((b & 0xE0) == 0xC0 && i + 1 < len) {
      const uint8_t b2 = bytes[i + 1];
      if ((b == 0xCD && b2 >= 0xB0 && b2 <= 0xBF) ||
          (b == 0xCE && b2 >= 0x86 && b2 <= 0xBF) ||
          (b == 0xCF && b2 >= 0x80 && b2 <= 0xBF)) {
        ++greekCount;
      } else if (b == 0xC3) {
        ++latinCount;
      }
      i += 2;
    } else if ((b & 0xF0) == 0xE0 && i + 2 < len) {
      const uint8_t b2 = bytes[i + 1];
      if (b == 0xE1 && b2 >= 0xBC && b2 <= 0xBF) {
        ++greekCount;
      }
      i += 3;
    } else if ((b & 0xF8) == 0xF0 && i + 3 < len) {
      i += 4;
    } else {
      ++i;
    }
  }

  return (greekCount > 0 && greekCount >= latinCount) ? "el-GR" : "de-DE";
}
} // namespace

LedController gLamp(BoardPins::LED_CTRL);
CameraManager gCamera;
AudioPlayer gAudio;
GeminiClient gGemini(Secrets::GEMINI_API_KEY);
TtsClient gTts(Secrets::GOOGLE_API_KEY);
PreviewServer gPreview;

struct ButtonState {
  int pin;
  int number;
  bool lastRaw;
  bool lastStable;
  unsigned long lastChangeMs;
};

ButtonState gButtons[] = {
    {BoardPins::BTN_1, 1, false, false, 0},
    {BoardPins::BTN_2, 2, false, false, 0},
    {BoardPins::BTN_3, 3, false, false, 0},
    {BoardPins::BTN_4, 4, false, false, 0},
    {BoardPins::BTN_5, 5, false, false, 0},
};

bool pollButtonPressed(ButtonState &btn, unsigned long now) {
  const bool rawPressed = (digitalRead(btn.pin) == LOW);

  if (rawPressed != btn.lastRaw) {
    btn.lastRaw = rawPressed;
    btn.lastChangeMs = now;
  }

  if ((now - btn.lastChangeMs) >= kDebounceMs &&
      rawPressed != btn.lastStable) {
    btn.lastStable = rawPressed;
    return btn.lastStable;
  }

  return false;
}

void adjustVolume(float delta, bool playFeedback) {
  const float oldVol = gAudio.getVolume();
  float newVol = oldVol + delta;
  if (newVol < kVolumeMin)
    newVol = kVolumeMin;
  if (newVol > kVolumeMax)
    newVol = kVolumeMax;

  gAudio.setVolume(newVol);
  Serial.printf("Lautstaerke: %d%%\n", static_cast<int>(newVol * 100.0f + 0.5f));

  if (playFeedback && newVol > 0.0f) {
    const float freq = (delta > 0.0f) ? 880.0f : 520.0f;
    gAudio.playTestTone(freq, 50, 0.25f * newVol);
  }
}

void playCancelTone() {
  const float vol = gAudio.getVolume();
  if (vol > 0.0f) {
    gAudio.playTestTone(330.0f, 120, 0.25f * vol);
  }
}

void pollButtonsDuringSpeech() {
  const unsigned long now = millis();
  if (pollButtonPressed(gButtons[1], now)) {
    Serial.println(gButtons[1].number);
    adjustVolume(kVolumeStep, false);
  }
  if (pollButtonPressed(gButtons[2], now)) {
    Serial.println(gButtons[2].number);
    adjustVolume(-kVolumeStep, false);
  }
  if (pollButtonPressed(gButtons[3], now)) {
    Serial.println(gButtons[3].number);
    if (!gTts.wasCancelled()) {
      Serial.println("Abbruch angefordert...");
      gTts.cancel();
    }
  }
}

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

  if (pollButtonPressed(gButtons[3], millis())) {
    Serial.println(gButtons[3].number);
    Serial.println("Vorlesen vor dem Start abgebrochen.");
    playCancelTone();
    return;
  }

  const char *languageCode = detectTtsLanguage(text);
  Serial.printf("Erkannte TTS-Sprache: %s\n", languageCode);

  // 4. An Google TTS schicken & vorlesen
  if (gTts.speak(text.c_str(), gAudio, languageCode,
                 pollButtonsDuringSpeech)) {
    Serial.println("Vorlesen fertig!");
  } else if (gTts.wasCancelled()) {
    Serial.println("Vorlesen abgebrochen.");
    playCancelTone();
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
  for (auto &btn : gButtons) {
    pinMode(btn.pin, INPUT_PULLUP);
  }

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
  Serial.println("\nBereit! 1=Scan, 2=Lauter, 3=Leiser, 4=Abbruch, 5=Testausgabe.");
  if (gPreview.begin(80)) {
    Serial.print("Foto-Vorschau im Browser: http://");
    Serial.print(WiFi.localIP());
    Serial.println("/");
  }
}

void loop() {
  const unsigned long now = millis();

  for (auto &btn : gButtons) {
    if (pollButtonPressed(btn, now)) {
      Serial.println(btn.number);
      if (btn.number == 1) {
        runScanAndRead();
      } else if (btn.number == 2) {
        adjustVolume(kVolumeStep, true);
      } else if (btn.number == 3) {
        adjustVolume(-kVolumeStep, true);
      } else if (btn.number == 4) {
        Serial.println("Abbruch (nichts aktiv).");
      }
    }
  }

  delay(10);
}
