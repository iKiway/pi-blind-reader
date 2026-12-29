#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

class AudioPlayer;

class TtsClient {
public:
  using TickCallback = void (*)();

  explicit TtsClient(const char *apiKey);
  bool speak(const char *text, AudioPlayer &player,
             const char *languageCode = "de-DE",
             TickCallback onTick = nullptr);
  void cancel();
  bool wasCancelled() const;

private:
  const char *apiKey_;
  std::atomic<bool> cancelRequested_{false};
};