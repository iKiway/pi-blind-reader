#pragma once

namespace BoardPins {

// --- Audio (MAX98357A I2S Mono-Verstaerker) ---
inline constexpr int I2S_DIN = 40;
inline constexpr int I2S_BCLK = 41;
inline constexpr int I2S_LRCLK = 42;

// --- Peripherie ---
inline constexpr int LED_CTRL = 1; // MOSFET fuer LED-Ring (HIGH = ein)

// --- Externe Taster (J4, aktiv LOW gegen GND) ---
inline constexpr int BTN_1 = 2;
inline constexpr int BTN_2 = 38;
inline constexpr int BTN_3 = 39;
inline constexpr int BTN_4 = 47;
inline constexpr int BTN_5 = 48;

// --- Kamera (OV5640, DVP 8-Bit) ---
inline constexpr int CAM_XCLK = 15;
inline constexpr int CAM_PCLK = 13;
inline constexpr int CAM_VSYNC = 6;
inline constexpr int CAM_HREF = 7;
inline constexpr int CAM_SIOD = 4; // SDA
inline constexpr int CAM_SIOC = 5; // SCL
inline constexpr int CAM_RESET = 14;
inline constexpr int CAM_PWDN = -1; // nicht belegt

inline constexpr int CAM_Y2 = 11; // D0
inline constexpr int CAM_Y3 = 9;  // D1
inline constexpr int CAM_Y4 = 8;  // D2
inline constexpr int CAM_Y5 = 10; // D3
inline constexpr int CAM_Y6 = 12; // D4
inline constexpr int CAM_Y7 = 18; // D5
inline constexpr int CAM_Y8 = 17; // D6
inline constexpr int CAM_Y9 = 16; // D7

} // namespace BoardPins
