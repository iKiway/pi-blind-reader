#pragma once

#include <ESP_I2S.h>
#include <cstdint>

class AudioPlayer {
public:
  bool begin(uint32_t sampleRate = 16000);
  void playTestTone(float frequencyHz = 440.0f, uint32_t durationMs = 500,
                    float amplitude = 0.25f);

private:
  I2SClass i2s_;
  uint32_t sampleRate_ = 16000;
  bool initialized_ = false;
};