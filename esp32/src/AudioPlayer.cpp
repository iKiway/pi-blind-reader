#include "AudioPlayer.hpp"
#include "BoardPins.hpp"

#include <cmath>

namespace {
constexpr float kTwoPi = 6.28318530718f;
constexpr size_t kChunkSamples = 256;
} // namespace

bool AudioPlayer::begin(uint32_t sampleRate) {
  sampleRate_ = sampleRate;

  // Reihenfolge: bclk, ws (LRCLK), dout (geht an DIN des MAX98357A)
  i2s_.setPins(BoardPins::I2S_BCLK, BoardPins::I2S_LRCLK, BoardPins::I2S_DIN);

  initialized_ = i2s_.begin(I2S_MODE_STD, sampleRate_, I2S_DATA_BIT_WIDTH_16BIT,
                            I2S_SLOT_MODE_MONO);
  return initialized_;
}

void AudioPlayer::playTestTone(float frequencyHz, uint32_t durationMs,
                               float amplitude) {
  if (!initialized_) {
    return;
  }

  if (amplitude < 0.0f)
    amplitude = 0.0f;
  if (amplitude > 1.0f)
    amplitude = 1.0f;

  const uint32_t totalSamples = (sampleRate_ * durationMs) / 1000;
  int16_t buffer[kChunkSamples];

  uint32_t sampleIndex = 0;
  while (sampleIndex < totalSamples) {
    size_t count = 0;
    while (count < kChunkSamples && sampleIndex < totalSamples) {
      const float phase = kTwoPi * frequencyHz *
                          static_cast<float>(sampleIndex) /
                          static_cast<float>(sampleRate_);
      buffer[count] =
          static_cast<int16_t>(std::sin(phase) * 32767.0f * amplitude);
      ++count;
      ++sampleIndex;
    }
    i2s_.write(buffer, count * sizeof(int16_t));
  }
}