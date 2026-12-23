#pragma once

#include <cstddef>
#include <cstdint>

class AudioPlayer;

class TtsClient {
public:
  explicit TtsClient(const char *apiKey);
  bool speak(const char *text, AudioPlayer &player,
             const char *languageCode = "de-DE");

private:
  const char *apiKey_;
};