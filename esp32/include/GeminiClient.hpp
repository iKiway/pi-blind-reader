#pragma once

#include <Arduino.h>
#include <cstddef>
#include <cstdint>

class GeminiClient {
public:
    explicit GeminiClient(const char* apiKey);
    bool readTextFromJpeg(const uint8_t* jpegData, size_t jpegLen, String& outText);

private:
    const char* apiKey_;
};
