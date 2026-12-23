# pi-blind-reader – ESP32-S3 Firmware

Firmware für das **pi-blind-reader** Vorlesegerät auf Basis einer eigenen Platine (Custom PCB) mit einem **ESP32-S3-WROOM-1-N16R8**.  
Das Projekt wird mit **PlatformIO** und dem **Arduino-Framework (ESP32 Core 3.x)** in modernem Embedded C++ aufgebaut.

---

## Hardware-Spezifikation

| Komponente | Spezifikation / Detail |
| :--- | :--- |
| **MCU** | ESP32-S3-WROOM-1-N16R8 |
| **Flash** | 16 MB Quad-SPI (`QIO`) |
| **PSRAM** | 8 MB Octal-PSRAM (`OPI`) |
| **USB** | Native USB-CDC über `IO19` / `IO20` (`115200 Baud`) |
| **Audio** | MAX98357A I2S Mono-Verstärker |
| **Beleuchtung** | LED-Ring über MOSFET (`HIGH` = an) |
| **Kamera** | OV5640 (DVP 8-Bit) |

---

## Pin-Belegung (Custom PCB)

### USB & Steuerung
| Signal | GPIO / Taster | Hinweis |
| :--- | :--- | :--- |
| `USB_D-` / `USB_D+` | `GPIO 19` / `GPIO 20` | Native USB-CDC (`ARDUINO_USB_MODE=1`) |
| `BOOT` | `SW1` | Bootloader-Modus aktivieren |
| `RESET` | `SW2` | Manueller Hardware-Reset |
| `LED_CTRL` | `GPIO 1` | LED-Ring MOSFET (`HIGH` = ein) |

### Audio (MAX98357A I2S)
| Signal | GPIO |
| :--- | :--- |
| `I2S_DIN` | `GPIO 40` |
| `I2S_BCLK` | `GPIO 41` |
| `I2S_LRCLK` | `GPIO 42` |

### Kamera (OV5640, DVP 8-Bit, laut `platine_v1.net`)
| Signal | GPIO | Signal | GPIO |
| :--- | :--- | :--- | :--- |
| `XCLK` | `GPIO 5` | `Y2` (`D0`) | `GPIO 11` |
| `PCLK` | `GPIO 10` | `Y3` (`D1`) | `GPIO 12` |
| `VSYNC` | `GPIO 6` | `Y4` (`D2`) | `GPIO 13` |
| `HREF` | `GPIO 7` | `Y5` (`D3`) | `GPIO 14` |
| `SIOD` (`SDA`) | `GPIO 8` | `Y6` (`D4`) | `GPIO 15` |
| `SIOC` (`SCL`) | `GPIO 9` | `Y7` (`D5`) | `GPIO 16` |
| `RESET` | `GPIO 21` | `Y8` (`D6`) | `GPIO 17` |
| `PWDN` | `GPIO 4` | `Y9` (`D7`) | `GPIO 18` |

### Externe Taster (`J4`, 6-polige Stiftleiste)
Anschlussleiste für externe Bedientaster gegen `GND` (laut Netzplan `platine_v1.net` 5 Taster-Leitungen + `GND`):

| Pin (`J4`) | Netz | GPIO | Hinweis |
| :--- | :--- | :--- | :--- |
| `Pin 1` | `/BTN_1` | `GPIO 2` | Taster 1 (gegen `GND`) |
| `Pin 2` | `/BTN_2` | `GPIO 38` | Taster 2 (gegen `GND`) |
| `Pin 3` | `/BTN_3` | `GPIO 39` | Taster 3 (gegen `GND`) |
| `Pin 4` | `/BTN_4` | `GPIO 47` | Taster 4 (gegen `GND`) |
| `Pin 5` | `/BTN_5` | `GPIO 48` | Taster 5 (gegen `GND`) |
| `Pin 6` | `GND` | – | Gemeinsame Masse für Taster |

---

## Flashen & Serieller Monitor

Da die Platine über **Native USB-CDC** angebunden ist, erfolgt das Umschalten in den Bootloader sowie der Neustart nach dem Flashen manuell über die Taster auf der Platine:

1. **In den Bootloader-Modus wechseln (vor dem Upload):**  
   Halte auf deiner Platine den **BOOT-Taster (`SW1`)** gedrückt, tippe kurz auf den **RESET-Taster (`SW2`)** und lasse `SW1` danach wieder los.
2. **Firmware bauen & flashen:**  
   ```bash
   pio run -t upload
   ```
3. **Firmware starten (nach dem Upload):**  
   Drücke einmal kurz den **RESET-Taster (`SW2`)**, damit der ESP32-S3 aus dem Bootloader in die neue Firmware startet.
4. **Seriellen Monitor öffnen:**  
   ```bash
   pio device monitor -b 115200
   ```

---

## Geplanter Aufbau (Entwicklungsetappen)

1. **Basis-Setup:** Minimale `platformio.ini` und `src/main.cpp` (Serial-Ausgabe von freiem Heap & PSRAM-Größe).
2. **Pin-Konfiguration:** Typsichere Pin-Definitionen in `include/BoardPins.hpp` (`constexpr` / `namespace`).
3. **LED-Steuerung:** Modul `LedController` (`include/LedController.hpp`, `src/LedController.cpp`) für den MOSFET auf `GPIO 1`.
4. **Audio-Ausgabe:** Modul `AudioPlayer` (`include/AudioPlayer.hpp`, `src/AudioPlayer.cpp`) für den MAX98357A (`ESP_I2S.h`) inkl. 440-Hz-Testton.
5. **Kamera-Gerüst:** Modul `CameraManager` (`include/CameraManager.hpp`, `src/CameraManager.cpp`) für die OV5640, per `ENABLE_CAMERA = 0` sauber deaktivierbar.
