#pragma once

#include <ESP_I2S.h>
#include <cstddef>
#include <cstdint>

class AudioPlayer {
public:
  bool begin(uint32_t sampleRate = 16000);
  void setVolume(float volume);
  float getVolume() const;
  void playTestTone(float frequencyHz = 440.0f, uint32_t durationMs = 500,
                    float amplitude = 0.25f);
void playPcm(const int16_t *samples, size_t sampleCount);

    private : I2SClass i2s_;
  uint32_t sampleRate_ = 16000;
  float volume_ = 0.25f;
  bool initialized_ = false;
};