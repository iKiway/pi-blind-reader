#include "GeminiClient.hpp"

#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <cstring>
#include <esp32-hal-psram.h>
#include <mbedtls/base64.h>

namespace {
constexpr const char *kModel = "gemini-3.5-flash-lite";
constexpr const char *kPrompt =
    "Du erhaeltst ein Foto eines Dokuments (Hinweis: Das Bild kann um 90 Grad "
    "gedreht sein - lies es in der richtigen Leserichtung). Das kann ein "
    "Brief, eine Buchseite, ein Artikel oder eine Notiz sein.\\n"
    "Deine Aufgabe: Identifiziere den Dokumententyp und extrahiere NUR den "
    "relevanten Hauptinhalt (lesbaren Text).\\n"
    "\\n"
    "REGELN FUER DEN INHALT:\\n"
    "1. SPRACHE: Behalte IMMER die Originalsprache bei (Deutsch, Griechisch, "
    "etc.). Uebersetze NICHT.\\n"
    "2. BEI BRIEFEN:\\n"
    "- Entferne Adressfelder, Kopfzeilen, Metadaten, Telefonnummern.\\n"
    "- Behalte Anrede, Textkoerper und Grussformel.\\n"
    "3. BEI BUCHSEITEN / ARTIKELN:\\n"
    "- Entferne Seitenzahlen, Kopfzeilen (Running Headers), "
    "Fussnoten-Referenzen.\\n"
    "- Verbinde getrennte Woerter am Zeilenende wieder korrekt.\\n"
    "4. ALLGEMEIN:\\n"
    "- Korrigiere Lesefehler, aber verfaelsche nicht den Inhalt.\\n"
    "- Entferne Rauschen (einzelne sinnlose Zeichenfragmente).\\n"
    "5. STRUKTUR & PAUSEN:\\n"
    "- Behalte sinnvolle Zeilenumbrueche und Absaetze bei (z. B. nach "
    "Ueberschriften, Anrede, Listeneintraegen, Grussformel).\\n"
    "- Setze nach Zeilenumbruechen ohne Satzzeichen einen Punkt oder "
    "Doppelpunkt, damit beim Vorlesen eine kurze Pause entsteht.\\n"
    "- Verbinde aber normale Zeilenumbrueche mitten im laufenden Satz wieder "
    "zu einem fluessigen Satz.\\n"
    "\\n"
    "Gib NUR den bereinigten Text zurueck, ohne Einleitung, Formatierung oder "
    "Erklaerung. "
    "Wenn kein Text lesbar ist, antworte nur mit: Kein Text erkannt.";
constexpr size_t kMaxRespBytes = 64 * 1024;

class PsramStream : public Stream {
public:
  PsramStream(char *buf, size_t capacity) : buf_(buf), capacity_(capacity) {}

  size_t write(uint8_t b) override {
    if (size_ + 1 >= capacity_)
      return 0;
    buf_[size_++] = static_cast<char>(b);
    return 1;
  }

  size_t write(const uint8_t *data, size_t len) override {
    const size_t space = (capacity_ > size_ + 1) ? (capacity_ - 1 - size_) : 0;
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
  char *buf_;
  size_t capacity_;
  size_t size_ = 0;
};

class ReadBufferStream : public Stream {
public:
  ReadBufferStream(const uint8_t *data, size_t len) : data_(data), len_(len) {}

  int available() override {
    return (pos_ < len_) ? static_cast<int>(len_ - pos_) : 0;
  }

  int read() override {
    return (pos_ < len_) ? static_cast<int>(data_[pos_++]) : -1;
  }

  int peek() override {
    return (pos_ < len_) ? static_cast<int>(data_[pos_]) : -1;
  }

  size_t readBytes(char *buffer, size_t length) override {
    const size_t avail = len_ - pos_;
    const size_t n = (length < avail) ? length : avail;
    if (n > 0) {
      std::memcpy(buffer, data_ + pos_, n);
      pos_ += n;
    }
    return n;
  }

  size_t write(uint8_t) override { return 0; }

private:
  const uint8_t *data_;
  size_t len_;
  size_t pos_ = 0;
};

bool parseHex4(const char *p, uint32_t &outVal) {
  uint32_t val = 0;
  for (int i = 0; i < 4; ++i) {
    const char c = p[i];
    if (c == '\0')
      return false;
    val <<= 4;
    if (c >= '0' && c <= '9') {
      val |= static_cast<uint32_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      val |= static_cast<uint32_t>(c - 'a' + 10);
    } else if (c >= 'A' && c <= 'F') {
      val |= static_cast<uint32_t>(c - 'A' + 10);
    } else {
      return false;
    }
  }
  outVal = val;
  return true;
}

void appendUtf8(uint32_t cp, String &out) {
  if (cp <= 0x7F) {
    out += static_cast<char>(cp);
  } else if (cp <= 0x7FF) {
    out += static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp <= 0xFFFF) {
    out += static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp <= 0x10FFFF) {
    out += static_cast<char>(0xF0 | ((cp >> 18) & 0x07));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

bool extractFirstJsonText(const char *json, String &outText) {
  const char *key = "\"text\"";
  const char *pos = std::strstr(json, key);
  if (pos == nullptr)
    return false;

  const char *p = std::strchr(pos + std::strlen(key), '"');
  if (p == nullptr)
    return false;
  ++p;

  outText = "";
  while (*p != '\0' && *p != '"') {
    if (*p == '\\' && *(p + 1) != '\0') {
      ++p;
      if (*p == 'n') {
        outText += '\n';
      } else if (*p == 'r') {
        // ignorieren
      } else if (*p == 't') {
        outText += ' ';
      } else if (*p == 'u') {
        uint32_t cp = 0;
        if (parseHex4(p + 1, cp)) {
          p += 4;
          if (cp >= 0xD800 && cp <= 0xDBFF && p[1] == '\\' && p[2] == 'u') {
            uint32_t low = 0;
            if (parseHex4(p + 3, low) && low >= 0xDC00 && low <= 0xDFFF) {
              cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
              p += 6;
            }
          }
          appendUtf8(cp, outText);
        } else {
          outText += *p;
        }
      } else {
        outText += *p;
      }
    } else {
      outText += *p;
    }
    ++p;
  }
  return outText.length() > 0;
}
} // namespace

GeminiClient::GeminiClient(const char *apiKey) : apiKey_(apiKey) {}

bool GeminiClient::readTextFromJpeg(const uint8_t *jpegData, size_t jpegLen,
                                    String &outText) {
  if (apiKey_ == nullptr || jpegData == nullptr || jpegLen == 0) {
    Serial.println("GEMINI: Ungueltige Eingabedaten");
    return false;
  }

  // 1. Base64-Groesse berechnen und in den PSRAM kodieren
  size_t b64Size = 0;
  mbedtls_base64_encode(nullptr, 0, &b64Size, jpegData, jpegLen);

  const char *prefix = "{\"contents\":[{\"parts\":[{\"text\":\"";
  const char *mid =
      "\"},{\"inline_data\":{\"mime_type\":\"image/jpeg\",\"data\":\"";
  const char *suffix = "\"}}]}]}";

  const size_t bodyCap = std::strlen(prefix) + std::strlen(kPrompt) +
                         std::strlen(mid) + b64Size + std::strlen(suffix) + 1;

  char *body = static_cast<char *>(ps_malloc(bodyCap));
  if (body == nullptr) {
    Serial.println("GEMINI: Kein PSRAM fuer Request-Body!");
    return false;
  }

  size_t offset = 0;
  auto appendStr = [&](const char *s) {
    const size_t n = std::strlen(s);
    std::memcpy(body + offset, s, n);
    offset += n;
  };

  appendStr(prefix);
  appendStr(kPrompt);
  appendStr(mid);

  size_t writtenB64 = 0;
  const int encRes =
      mbedtls_base64_encode(reinterpret_cast<unsigned char *>(body + offset),
                            bodyCap - offset, &writtenB64, jpegData, jpegLen);
  if (encRes != 0) {
    Serial.printf("GEMINI: Base64-Encode-Fehler: %d\n", encRes);
    free(body);
    return false;
  }
  offset += writtenB64;
  appendStr(suffix);

  // 2. HTTPS-POST an Gemini
  WiFiClientSecure client;
  client.setInsecure(); // Fuer Prototyp ohne Root-CA
  client.setHandshakeTimeout(15);

  HTTPClient http;
  String url = "https://generativelanguage.googleapis.com/v1beta/models/";
  url += kModel;
  url += ":generateContent?key=";
  url += apiKey_;

  if (!http.begin(client, url)) {
    Serial.println("GEMINI: http.begin() fehlgeschlagen");
    free(body);
    return false;
  }

  http.setConnectTimeout(15000);
  http.setTimeout(30000);
  http.setReuse(false);
  http.addHeader("Content-Type", "application/json");

  Serial.printf("GEMINI: Sende %u Bytes JPEG (%u Bytes JSON)...\n",
                static_cast<unsigned>(jpegLen), static_cast<unsigned>(offset));

  ReadBufferStream bodyStream(reinterpret_cast<const uint8_t *>(body), offset);
  const int httpCode = http.sendRequest("POST", &bodyStream, offset);
  free(body); // Request-Puffer sofort freigeben

  if (httpCode != HTTP_CODE_OK) {
    Serial.printf("GEMINI HTTP-Fehler: %d\n", httpCode);
    if (httpCode < 0) {
      char tlsErr[128] = {};
      const int tlsCode = client.lastError(tlsErr, sizeof(tlsErr));
      Serial.printf("GEMINI TLS-Fehler (%d): %s\n", tlsCode, tlsErr);
    } else {
      Serial.println(http.getString());
    }
    http.end();
    return false;
  }

  char *respBuf = static_cast<char *>(ps_malloc(kMaxRespBytes));
  if (respBuf == nullptr) {
    Serial.println("GEMINI: Kein PSRAM fuer Antwort!");
    http.end();
    return false;
  }

  PsramStream stream(respBuf, kMaxRespBytes);
  http.writeToStream(&stream);
  http.end();
  respBuf[stream.size()] = '\0';

  const bool ok = extractFirstJsonText(respBuf, outText);
  free(respBuf);

  if (!ok) {
    Serial.println("GEMINI: Kein 'text'-Feld in Antwort gefunden!");
  }
  return ok;
}
