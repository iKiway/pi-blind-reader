#include "TtsClient.hpp"
#include "AudioPlayer.hpp"

#include <Arduino.h>
#include <HTTPClient.h>
#include <MP3DecoderHelix.h>
#include <WiFiClientSecure.h>
#include <cstring>
#include <esp32-hal-psram.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <mbedtls/base64.h>
#include <vector>

namespace {
constexpr size_t kMaxJsonBytes    = 512 * 1024; // 512 KB im PSRAM (reicht fuer ~2 Min. MP3!)
constexpr size_t kFirstChunkChars = 200;        // schneller Start
constexpr size_t kMaxChunkChars   = 500;        // MP3 ist ~8x kleiner -> groessere Abschnitte
constexpr size_t kMp3FeedBytes    = 256;        // kleine Slices fuer sofortigen Abbruch
constexpr uint32_t kPrefetchStack = 12288;      // genug Stack fuer TLS/HTTPS
constexpr uint32_t kSampleRateHz  = 16000;

AudioPlayer* gActivePlayer           = nullptr;
TtsClient::TickCallback gActiveTick  = nullptr;
std::atomic<bool>* gActiveCancelFlag = nullptr;
bool gLoggedFormat                   = false;

void mp3DataCallback(MP3FrameInfo& info, int16_t* pcmBuffer, size_t len, void*) {
    if (gActiveTick != nullptr) {
        gActiveTick();
    }

    if (gActiveCancelFlag != nullptr && gActiveCancelFlag->load()) {
        return;
    }

    if (gActivePlayer == nullptr || pcmBuffer == nullptr || len == 0) {
        return;
    }

    if (!gLoggedFormat) {
        Serial.printf("MP3-Format: %d Hz, %d Kanal/Kanaele, %d bps\n",
                      info.samprate, info.nChans, info.bitrate);
        gLoggedFormat = true;
    }

    if (info.nChans == 1) {
        gActivePlayer->playPcm(pcmBuffer, len);
    } else if (info.nChans == 2) {
        // Stereo -> Mono (linker Kanal)
        const size_t monoCount = len / 2;
        for (size_t i = 0; i < monoCount; ++i) {
            pcmBuffer[i] = pcmBuffer[i * 2];
        }
        gActivePlayer->playPcm(pcmBuffer, monoCount);
    }
}

class PsramStream : public Stream {
public:
    PsramStream(char* buf, size_t capacity) : buf_(buf), capacity_(capacity) {}

    size_t write(uint8_t b) override {
        if (size_ + 1 >= capacity_) return 0;
        buf_[size_++] = static_cast<char>(b);
        return 1;
    }

    size_t write(const uint8_t* data, size_t len) override {
        const size_t space  = (capacity_ > size_ + 1) ? (capacity_ - 1 - size_) : 0;
        const size_t toCopy = (len < space) ? len : space;
        if (toCopy > 0) {
            std::memcpy(buf_ + size_, data, toCopy);
            size_ += toCopy;
        }
        return toCopy;
    }

    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    size_t size() const { return size_; }

private:
    char* buf_;
    size_t capacity_;
    size_t size_ = 0;
};

struct Mp3Clip {
    uint8_t* mp3Buf = nullptr;
    size_t mp3Len   = 0;
    bool ok         = false;
    bool isEnd      = false;
};

struct PrefetchContext {
    const char* apiKey;
    const char* languageCode;
    const std::vector<String>* chunks;
    QueueHandle_t queue;
    SemaphoreHandle_t doneSem;
    std::atomic<bool>* cancelFlag;
};

String escapeJson(const char* input) {
    String out;
    for (const char* p = input; *p != '\0'; ++p) {
        if (*p == '"' || *p == '\\') {
            out += '\\';
            out += *p;
        } else if (*p == '\n') {
            out += "\\n";
        } else if (*p == '\r') {
            // ignorieren
        } else if (*p == '\t') {
            out += ' ';
        } else {
            out += *p;
        }
    }
    return out;
}

const char* standardVoiceForLanguage(const char* languageCode) {
    if (languageCode == nullptr) {
        return "de-DE-Standard-A";
    }
    if (std::strcmp(languageCode, "el-GR") == 0) {
        return "el-GR-Standard-A";
    }
    if (std::strcmp(languageCode, "de-DE") == 0) {
        return "de-DE-Standard-A";
    }
    return nullptr;
}

bool fetchChunkToMp3(const char* apiKey, const char* text, const char* languageCode, Mp3Clip& out) {
    out = {};

    WiFiClientSecure client;
    client.setInsecure(); // Fuer Prototyp ohne Root-CA

    HTTPClient http;
    String url = "https://texttospeech.googleapis.com/v1/text:synthesize?key=";
    url += apiKey;

    if (!http.begin(client, url)) {
        Serial.println("TTS: http.begin() fehlgeschlagen");
        return false;
    }

    http.setTimeout(25000);
    http.addHeader("Content-Type", "application/json");

    const char* effectiveLang = (languageCode != nullptr) ? languageCode : "de-DE";
    const char* voiceName     = standardVoiceForLanguage(effectiveLang);

    String payload = "{";
    payload += "\"input\":{\"text\":\"" + escapeJson(text) + "\"},";
    payload += "\"voice\":{\"languageCode\":\"" + String(effectiveLang) + "\"";
    if (voiceName != nullptr) {
        payload += ",\"name\":\"" + String(voiceName) + "\"";
    } else {
        payload += ",\"ssmlGender\":\"NEUTRAL\"";
    }
    payload += "},";
    payload += "\"audioConfig\":{\"audioEncoding\":\"MP3\","
               "\"sampleRateHertz\":" + String(kSampleRateHz) + "}";
    payload += "}";

    const unsigned long t0 = millis();
    const int httpCode = http.POST(payload);
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("TTS HTTP-Fehler: %d\n", httpCode);
        Serial.println(http.getString());
        http.end();
        return false;
    }

    char* jsonBuf = static_cast<char*>(ps_malloc(kMaxJsonBytes));
    if (jsonBuf == nullptr) {
        Serial.println("TTS: Kein PSRAM verfuegbar!");
        http.end();
        return false;
    }

    PsramStream psramStream(jsonBuf, kMaxJsonBytes);
    const int written = http.writeToStream(&psramStream);
    http.end();

    const size_t totalRead = psramStream.size();
    jsonBuf[totalRead] = '\0';
    Serial.printf("TTS-MP3: %u Bytes JSON in %lu ms (writeToStream=%d)\n",
                  static_cast<unsigned>(totalRead),
                  static_cast<unsigned long>(millis() - t0),
                  written);

    const char* key = "\"audioContent\"";
    const char* pos = std::strstr(jsonBuf, key);
    if (pos == nullptr) {
        Serial.println("TTS: 'audioContent' nicht gefunden");
        free(jsonBuf);
        return false;
    }

    const char* startQuote = std::strchr(pos + std::strlen(key), '"');
    if (startQuote == nullptr) {
        Serial.println("TTS: Start-Anfuehrungszeichen fehlt");
        free(jsonBuf);
        return false;
    }
    ++startQuote;

    const char* endQuote = std::strchr(startQuote, '"');
    if (endQuote == nullptr) {
        Serial.println("TTS: End-Anfuehrungszeichen fehlt (Abschnitt zu lang?)");
        free(jsonBuf);
        return false;
    }

    const size_t b64Len = static_cast<size_t>(endQuote - startQuote);
    size_t decodedLen = 0;
    mbedtls_base64_decode(nullptr, 0, &decodedLen,
                          reinterpret_cast<const unsigned char*>(startQuote),
                          b64Len);

    uint8_t* mp3Bytes = static_cast<uint8_t*>(ps_malloc(decodedLen));
    if (mp3Bytes == nullptr) {
        Serial.println("TTS: ps_malloc fuer MP3 fehlgeschlagen");
        free(jsonBuf);
        return false;
    }

    size_t actualLen = 0;
    const int decRes = mbedtls_base64_decode(
        mp3Bytes, decodedLen, &actualLen,
        reinterpret_cast<const unsigned char*>(startQuote), b64Len);
    free(jsonBuf);

    if (decRes != 0 || actualLen == 0) {
        Serial.printf("TTS Base64-Fehler: %d (len=%u)\n", decRes,
                      static_cast<unsigned>(actualLen));
        free(mp3Bytes);
        return false;
    }

    out.mp3Buf = mp3Bytes;
    out.mp3Len = actualLen;
    out.ok     = true;
    return true;
}

void drainQueue(QueueHandle_t queue) {
    Mp3Clip pending;
    while (xQueueReceive(queue, &pending, 0) == pdTRUE) {
        if (pending.mp3Buf != nullptr) {
            free(pending.mp3Buf);
        }
    }
}

void prefetchTaskFn(void* arg) {
    auto* ctx = static_cast<PrefetchContext*>(arg);

    for (size_t i = 0; i < ctx->chunks->size(); ++i) {
        if (ctx->cancelFlag->load()) {
            break;
        }

        const String& chunk = (*ctx->chunks)[i];
        Serial.printf("TTS: Lade Abschnitt %u/%u im Hintergrund (%u Zeichen)...\n",
                      static_cast<unsigned>(i + 1),
                      static_cast<unsigned>(ctx->chunks->size()),
                      static_cast<unsigned>(chunk.length()));

        Mp3Clip clip;
        fetchChunkToMp3(ctx->apiKey, chunk.c_str(), ctx->languageCode, clip);

        bool sent = false;
        while (!ctx->cancelFlag->load()) {
            if (xQueueSend(ctx->queue, &clip, pdMS_TO_TICKS(50)) == pdTRUE) {
                sent = true;
                break;
            }
        }

        if (!sent) {
            if (clip.mp3Buf != nullptr) {
                free(clip.mp3Buf);
            }
            break;
        }

        if (!clip.ok) {
            break;
        }
    }

    if (!ctx->cancelFlag->load()) {
        Mp3Clip endClip;
        endClip.isEnd = true;
        while (!ctx->cancelFlag->load()) {
            if (xQueueSend(ctx->queue, &endClip, pdMS_TO_TICKS(50)) == pdTRUE) {
                break;
            }
        }
    }

    xSemaphoreGive(ctx->doneSem);
    vTaskDelete(nullptr);
}

// Sucht eine saubere Trennstelle (Satzende oder Leerzeichen) bis maxLen Bytes
size_t findSplitPos(const char* text, size_t remaining, size_t maxLen) {
    if (remaining <= maxLen) {
        return remaining;
    }

    size_t lastSentenceEnd = 0;
    size_t lastSpace       = 0;

    for (size_t i = 0; i < maxLen; ++i) {
        const char c = text[i];
        if (c == ' ' || c == '\n' || c == '\t') {
            lastSpace = i + 1;
        }
        if ((c == '.' || c == '!' || c == '?' || c == ';') &&
            (i + 1 >= maxLen || text[i + 1] == ' ' || text[i + 1] == '\n')) {
            lastSentenceEnd = i + 1;
        }
    }

    if (lastSentenceEnd > 0) return lastSentenceEnd;
    if (lastSpace > 0) return lastSpace;

    // Nicht mitten in einem mehrbytigen UTF-8-Zeichen (z. B. Griechisch) trennen
    size_t split = maxLen;
    while (split > 0 && (static_cast<uint8_t>(text[split]) & 0xC0) == 0x80) {
        --split;
    }
    return (split > 0) ? split : maxLen;
}

std::vector<String> splitIntoChunks(const char* text, size_t firstMaxLen, size_t maxLen) {
    std::vector<String> chunks;
    const size_t totalLen = std::strlen(text);
    size_t offset = 0;

    while (offset < totalLen) {
        while (offset < totalLen && (text[offset] == ' ' || text[offset] == '\n' || text[offset] == '\r')) {
            ++offset;
        }
        if (offset >= totalLen) break;

        const size_t remaining = totalLen - offset;
        const size_t limit     = chunks.empty() ? firstMaxLen : maxLen;
        const size_t chunkLen  = findSplitPos(text + offset, remaining, limit);

        String chunk;
        chunk.reserve(chunkLen + 1);
        for (size_t i = 0; i < chunkLen; ++i) {
            chunk += text[offset + i];
        }
        chunk.trim();

        if (chunk.length() > 0) {
            chunks.push_back(chunk);
        }

        offset += chunkLen;
    }

    return chunks;
}
} // namespace

TtsClient::TtsClient(const char* apiKey) : apiKey_(apiKey) {}

void TtsClient::cancel() { cancelRequested_.store(true); }

bool TtsClient::wasCancelled() const { return cancelRequested_.load(); }

bool TtsClient::speak(const char* text, AudioPlayer& player, const char* languageCode,
                      TickCallback onTick) {
    cancelRequested_.store(false);

    if (apiKey_ == nullptr || text == nullptr) {
        Serial.println("TTS: API-Key oder Text ist null");
        return false;
    }

    std::vector<String> chunks = splitIntoChunks(text, kFirstChunkChars, kMaxChunkChars);
    if (chunks.empty()) {
        return false;
    }

    QueueHandle_t queue       = xQueueCreate(2, sizeof(Mp3Clip));
    SemaphoreHandle_t doneSem = xSemaphoreCreateBinary();
    if (queue == nullptr || doneSem == nullptr) {
        if (queue != nullptr) vQueueDelete(queue);
        if (doneSem != nullptr) vSemaphoreDelete(doneSem);
        Serial.println("TTS: FreeRTOS-Queue konnte nicht erstellt werden");
        return false;
    }

    PrefetchContext ctx = {apiKey_, languageCode, &chunks, queue, doneSem, &cancelRequested_};

    const BaseType_t created = xTaskCreatePinnedToCore(
        prefetchTaskFn,
        "tts_prefetch",
        kPrefetchStack,
        &ctx,
        1,
        nullptr,
        0 // Kern 0: Netzwerk/HTTPS; Kern 1: MP3-Decoding + I2S
    );

    if (created != pdPASS) {
        vQueueDelete(queue);
        vSemaphoreDelete(doneSem);
        Serial.println("TTS: Prefetch-Task konnte nicht gestartet werden");
        return false;
    }

    gActivePlayer     = &player;
    gActiveTick       = onTick;
    gActiveCancelFlag = &cancelRequested_;
    gLoggedFormat     = false;
    libhelix::MP3DecoderHelix mp3(mp3DataCallback);

    bool allOk = true;
    int played = 0;

    while (!cancelRequested_.load()) {
        Mp3Clip clip;
        while (!cancelRequested_.load() &&
               xQueueReceive(queue, &clip, pdMS_TO_TICKS(20)) != pdTRUE) {
            if (onTick != nullptr) {
                onTick();
            }
        }
        if (cancelRequested_.load()) {
            break;
        }
        if (clip.isEnd) {
            break;
        }
        if (!clip.ok) {
            allOk = false;
            continue;
        }

        ++played;
        Serial.printf("TTS: Spiele MP3 Abschnitt %d/%u ab (%u Bytes MP3)...\n",
                      played,
                      static_cast<unsigned>(chunks.size()),
                      static_cast<unsigned>(clip.mp3Len));

        mp3.begin();
        size_t mp3Offset = 0;
        while (mp3Offset < clip.mp3Len && !cancelRequested_.load()) {
            size_t feed = clip.mp3Len - mp3Offset;
            if (feed > kMp3FeedBytes) {
                feed = kMp3FeedBytes;
            }
            mp3.write(clip.mp3Buf + mp3Offset, feed);
            mp3Offset += feed;
            if (onTick != nullptr && !cancelRequested_.load()) {
                onTick();
            }
        }
        mp3.end();

        free(clip.mp3Buf);
    }

    gActiveTick       = nullptr;
    gActiveCancelFlag = nullptr;
    gActivePlayer     = nullptr;

    // Queue leeren, waehrend der Prefetch-Task sauber beendet wird
    while (xSemaphoreTake(doneSem, pdMS_TO_TICKS(50)) != pdTRUE) {
        drainQueue(queue);
    }
    drainQueue(queue);

    vSemaphoreDelete(doneSem);
    vQueueDelete(queue);

    return !cancelRequested_.load() && allOk && (played > 0);
}
