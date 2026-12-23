#include "PreviewServer.hpp"

#include <cstring>
#include <esp32-hal-psram.h>
#include <esp_http_server.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
httpd_handle_t gServer = nullptr;
SemaphoreHandle_t gMutex = nullptr;

uint8_t* gJpegBuf = nullptr;
size_t gJpegLen   = 0;
uint32_t gPhotoId = 0;
String gLastText  = "Noch kein Scan durchgefuehrt.";

void ensureMutex() {
    if (gMutex == nullptr) {
        gMutex = xSemaphoreCreateMutex();
    }
}

String escapeHtml(const String& input) {
    String out;
    out.reserve(input.length());
    for (size_t i = 0; i < input.length(); ++i) {
        const char c = input[i];
        if (c == '&')      out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else               out += c;
    }
    return out;
}

esp_err_t indexHandler(httpd_req_t* req) {
    String textCopy;
    size_t lenCopy = 0;
    uint32_t idCopy = 0;

    if (gMutex != nullptr && xSemaphoreTake(gMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        textCopy = gLastText;
        lenCopy  = gJpegLen;
        idCopy   = gPhotoId;
        xSemaphoreGive(gMutex);
    }

    String html;
    html.reserve(1024);
    html += "<!DOCTYPE html><html lang='de'><head><meta charset='utf-8'>";
    html += "<meta http-equiv='refresh' content='3'>";
    html += "<title>pi-blind-reader Vorschau</title>";
    html += "<style>body{font-family:sans-serif;max-width:900px;margin:20px auto;padding:0 16px;background:#111;color:#eee;}";
    html += "img{max-width:100%;border:1px solid #444;border-radius:6px;}";
    html += "pre{white-space:pre-wrap;background:#222;padding:12px;border-radius:6px;}</style></head><body>";
    html += "<h2>pi-blind-reader &ndash; Letztes Foto</h2>";

    if (lenCopy > 0) {
        html += "<p>Scan #";
        html += String(idCopy);
        html += " (";
        html += String(static_cast<unsigned long>(lenCopy));
        html += " Bytes JPEG) &ndash; aktualisiert alle 3 s</p>";
        html += "<img src='/last.jpg?v=";
        html += String(idCopy);
        html += "' alt='Letztes Foto'>";
    } else {
        html += "<p>Noch kein Foto aufgenommen. Dr&uuml;cke <b>BTN_1</b> auf der Platine.</p>";
    }

    html += "<h3>Erkannter Text</h3><pre>";
    html += escapeHtml(textCopy);
    html += "</pre></body></html>";

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, html.c_str(), html.length());
}

esp_err_t jpegHandler(httpd_req_t* req) {
    if (gMutex == nullptr || xSemaphoreTake(gMutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Busy");
        return ESP_FAIL;
    }

    if (gJpegBuf == nullptr || gJpegLen == 0) {
        xSemaphoreGive(gMutex);
        httpd_resp_send_404(req);
        return ESP_OK;
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    const esp_err_t res = httpd_resp_send(req, reinterpret_cast<const char*>(gJpegBuf), gJpegLen);
    xSemaphoreGive(gMutex);
    return res;
}
} // namespace

bool PreviewServer::begin(uint16_t port) {
    ensureMutex();

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port    = port;

    if (httpd_start(&gServer, &config) != ESP_OK) {
        Serial.println("PREVIEW: HTTP-Server konnte nicht gestartet werden!");
        return false;
    }

    httpd_uri_t indexUri = {};
    indexUri.uri     = "/";
    indexUri.method  = HTTP_GET;
    indexUri.handler = indexHandler;

    httpd_uri_t jpegUri = {};
    jpegUri.uri     = "/last.jpg";
    jpegUri.method  = HTTP_GET;
    jpegUri.handler = jpegHandler;

    httpd_register_uri_handler(gServer, &indexUri);
    httpd_register_uri_handler(gServer, &jpegUri);
    return true;
}

void PreviewServer::setLastPhoto(const uint8_t* jpegData, size_t jpegLen) {
    if (jpegData == nullptr || jpegLen == 0) {
        return;
    }
    ensureMutex();

    uint8_t* copy = static_cast<uint8_t*>(ps_malloc(jpegLen));
    if (copy == nullptr) {
        Serial.println("PREVIEW: Kein PSRAM fuer Foto-Kopie!");
        return;
    }
    std::memcpy(copy, jpegData, jpegLen);

    if (xSemaphoreTake(gMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
        free(gJpegBuf);
        gJpegBuf = copy;
        gJpegLen = jpegLen;
        ++gPhotoId;
        xSemaphoreGive(gMutex);
    } else {
        free(copy);
    }
}

void PreviewServer::setLastText(const String& text) {
    ensureMutex();
    if (xSemaphoreTake(gMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
        gLastText = text;
        xSemaphoreGive(gMutex);
    }
}
