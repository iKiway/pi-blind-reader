#include "CameraManager.hpp"
#include "BoardPins.hpp"

#include <Arduino.h>

namespace {
constexpr int kMaxInitAttempts = 3;

void resetCameraHardware() {
    if (BoardPins::CAM_PWDN >= 0) {
        pinMode(BoardPins::CAM_PWDN, OUTPUT);
        digitalWrite(BoardPins::CAM_PWDN, LOW);
    }
    if (BoardPins::CAM_RESET >= 0) {
        pinMode(BoardPins::CAM_RESET, OUTPUT);
        digitalWrite(BoardPins::CAM_RESET, LOW);
        delay(50);
        digitalWrite(BoardPins::CAM_RESET, HIGH);
        delay(100);
    }
}
} // namespace

bool CameraManager::begin() {
    if (initialized_) {
        return true;
    }

    camera_config_t config = {};
    config.ledc_channel = LEDC_CHANNEL_0;
    config.ledc_timer   = LEDC_TIMER_0;

    config.pin_d0 = BoardPins::CAM_Y2;
    config.pin_d1 = BoardPins::CAM_Y3;
    config.pin_d2 = BoardPins::CAM_Y4;
    config.pin_d3 = BoardPins::CAM_Y5;
    config.pin_d4 = BoardPins::CAM_Y6;
    config.pin_d5 = BoardPins::CAM_Y7;
    config.pin_d6 = BoardPins::CAM_Y8;
    config.pin_d7 = BoardPins::CAM_Y9;

    config.pin_xclk  = BoardPins::CAM_XCLK;
    config.pin_pclk  = BoardPins::CAM_PCLK;
    config.pin_vsync = BoardPins::CAM_VSYNC;
    config.pin_href  = BoardPins::CAM_HREF;

    config.pin_sccb_sda = BoardPins::CAM_SIOD;
    config.pin_sccb_scl = BoardPins::CAM_SIOC;

    config.pin_pwdn  = BoardPins::CAM_PWDN;
    config.pin_reset = BoardPins::CAM_RESET;

    config.xclk_freq_hz = 20000000;
    config.pixel_format = PIXFORMAT_JPEG;
    config.frame_size   = FRAMESIZE_SXGA; // 1280x1024: guter Kompromiss aus Schaerfe & Groesse
    config.jpeg_quality = 15;             // guter Kompromiss: scharfer Text & ~2x kleinerer Upload
    config.fb_count     = 1;
    config.fb_location  = CAMERA_FB_IN_PSRAM;
    config.grab_mode    = CAMERA_GRAB_LATEST;

    esp_err_t err = ESP_FAIL;
    for (int attempt = 1; attempt <= kMaxInitAttempts; ++attempt) {
        resetCameraHardware();
        err = esp_camera_init(&config);
        if (err == ESP_OK) {
            sensor_t* sensor = esp_camera_sensor_get();
            if (sensor != nullptr) {
                sensor->set_hmirror(sensor, 1); // Horizontal spiegeln (spiegelverkehrt beheben)
                // Falls es auch auf dem Kopf steht:
                // sensor->set_vflip(sensor, 1);
            }
            initialized_ = true;
            return true;
        }
        Serial.printf("CAM: Versuch %d/%d fehlgeschlagen (0x%x)\n", attempt, kMaxInitAttempts, err);
        esp_camera_deinit();
        delay(150);
    }

    Serial.printf("CAM: Init endgueltig fehlgeschlagen (0x%x)\n", err);
    return false;
}

void CameraManager::sleep() {
    if (initialized_) {
        esp_camera_deinit();
        initialized_ = false;
    }
    if (BoardPins::CAM_PWDN >= 0) {
        pinMode(BoardPins::CAM_PWDN, OUTPUT);
        digitalWrite(BoardPins::CAM_PWDN, HIGH); // Kamera komplett stromsparend & kalt
    }
}

camera_fb_t* CameraManager::captureJpeg(int warmupFrames) {
    if (!initialized_) {
        return nullptr;
    }

    // Erste Frames verwerfen, damit Belichtung/Weissabgleich mit Lampe stimmen
    for (int i = 0; i < warmupFrames; ++i) {
        camera_fb_t* discard = esp_camera_fb_get();
        if (discard != nullptr) {
            esp_camera_fb_return(discard);
        }
        delay(100);
    }

    return esp_camera_fb_get();
}

void CameraManager::releaseFrame(camera_fb_t* fb) {
    if (fb != nullptr) {
        esp_camera_fb_return(fb);
    }
}
