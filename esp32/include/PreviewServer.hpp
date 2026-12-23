#pragma once

#include <Arduino.h>
#include <cstddef>
#include <cstdint>

class PreviewServer {
public:
    bool begin(uint16_t port = 80);
    void setLastPhoto(const uint8_t* jpegData, size_t jpegLen);
    void setLastText(const String& text);
};
