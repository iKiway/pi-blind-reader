#include "AudioPlayer.hpp"
#include "BoardPins.hpp"

#include <cmath>

namespace {
constexpr float kTwoPi = 6.28318530718f;
constexpr size_t kChunkSamples = 256;

float clampUnit(float value) {
  if (value < 0.0f)
    return 0.0f;
  if (value > 1.0f)
    return 1.0f;
  return value;
}
} // namespace

bool AudioPlayer::begin(uint32_t sampleRate) {
  sampleRate_ = sampleRate;
  i2s_.setPins(BoardPins::I2S_BCLK, BoardPins::I2S_LRCLK, BoardPins::I2S_DIN);

  initialized_ = i2s_.begin(I2S_MODE_STD, sampleRate_, I2S_DATA_BIT_WIDTH_16BIT,
                            I2S_SLOT_MODE_MONO);
  return initialized_;
}

void AudioPlayer::setVolume(float volume) { volume_ = clampUnit(volume); }

float AudioPlayer::getVolume() const { return volume_; }

void AudioPlayer::playTestTone(float frequencyHz, uint32_t durationMs,
                               float amplitude) {
  if (!initialized_) {
    return;
  }

  amplitude = clampUnit(amplitude);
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

void AudioPlayer::playPcm(const int16_t *samples, size_t sampleCount) {
  if (!initialized_ || samples == nullptr || sampleCount == 0) {
    return;
  }

  int16_t buffer[kChunkSamples];
  size_t offset = 0;

  while (offset < sampleCount) {
    size_t count = sampleCount - offset;
    if (count > kChunkSamples) {
      count = kChunkSamples;
    }

    for (size_t i = 0; i < count; ++i) {
      buffer[i] = static_cast<int16_t>(static_cast<float>(samples[offset + i]) *
                                       volume_);
    }

    i2s_.write(buffer, count * sizeof(int16_t));
    offset += count;
  }
}