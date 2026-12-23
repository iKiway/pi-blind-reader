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

// --- Kamera (OV5640, DVP 8-Bit, laut platine_v1.net) ---
inline constexpr int CAM_XCLK  = 5;  // IO5
inline constexpr int CAM_PCLK  = 10; // IO10
inline constexpr int CAM_VSYNC = 6;  // IO6
inline constexpr int CAM_HREF  = 7;  // IO7
inline constexpr int CAM_SIOD  = 8;  // IO8 (SDA)
inline constexpr int CAM_SIOC  = 9;  // IO9 (SCL)
inline constexpr int CAM_RESET = 21; // IO21
inline constexpr int CAM_PWDN  = 4;  // IO4

inline constexpr int CAM_Y2 = 11; // D0 (IO11)
inline constexpr int CAM_Y3 = 12; // D1 (IO12)
inline constexpr int CAM_Y4 = 13; // D2 (IO13)
inline constexpr int CAM_Y5 = 14; // D3 (IO14)
inline constexpr int CAM_Y6 = 15; // D4 (IO15)
inline constexpr int CAM_Y7 = 16; // D5 (IO16)
inline constexpr int CAM_Y8 = 17; // D6 (IO17)
inline constexpr int CAM_Y9 = 18; // D7 (IO18)

} // namespace BoardPins
