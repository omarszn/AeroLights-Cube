#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <time.h>

// Single source of truth for both sketches and the release workflow.
#define FW_VERSION "2.5.13"
#define AERO_OWNER "omarszn"
#define AERO_PROJECT "AeroLights-Cube"
#define GITHUB_REPO AERO_OWNER "/" AERO_PROJECT

namespace AeroOTA {
constexpr char API[] = "https://api.github.com/repos/" GITHUB_REPO "/releases/latest";
constexpr char DOWNLOADS[] = "https://github.com/" GITHUB_REPO "/releases/download/";
#if defined(CONFIG_IDF_TARGET_ESP32S3)
constexpr char ASSET[] = "AircraftLights-ESP32S3.bin";
#elif defined(CONFIG_IDF_TARGET_ESP32)
constexpr char ASSET[] = "AeroCube-ESP32.bin";
#else
#error "AeroLights-Cube supports only ESP32-S3 and classic ESP32"
#endif

struct Release {
  String tag, url, digest, notes;
  size_t bytes = 0;
};

inline bool versionParts(const String &tag, unsigned long out[3]) {
  const char *p = tag.c_str();
  if (*p == 'v') ++p;
  for (int i=0; i<3; ++i) {
    if (*p < '0' || *p > '9') return false;
    char *end;
    out[i] = strtoul(p, &end, 10);
    if (out[i] > 999999 || *end != (i == 2 ? '\0' : '.')) return false;
    p = end + 1;
  }
  return true;
}

inline bool newer(const String &tag) {
  unsigned long local[3], remote[3];
  if (!versionParts(FW_VERSION,local) || !versionParts(tag,remote)) return false;
  for (int i=0; i<3; ++i)
    if (local[i] != remote[i]) return remote[i] > local[i];
  return false;
}

inline String expectedUrl(const String &tag) {
  return String(DOWNLOADS) + tag + "/" + ASSET;
}

// Reads a response body in small pieces so no large contiguous buffer is needed.
class Body {
  NetworkClient &client;
  uint8_t buffer[512];
  size_t pos = 0, used = 0;
  bool refill() {
    if (pos < used) return true;
    uint32_t start = millis();
    do {
      int available = client.available();
      if (available > 0) {
        int n = client.read(buffer, min(size_t(available), sizeof(buffer)));
        if (n > 0) { pos = 0; used = n; return true; }
      } else if (!client.connected()) return false;
      delay(2);
    } while (millis() - start < 10000);
    return false;
  }
public:
  explicit Body(NetworkClient &source) : client(source) {}
  int peek() { return refill() ? buffer[pos] : -1; }
  int read() { return refill() ? buffer[pos++] : -1; }
  size_t readBytes(char *dest, size_t length) {
    size_t copied = 0;
    while (copied < length && refill()) {
      size_t n = min(length - copied, used - pos);
      memcpy(dest + copied, buffer + pos, n);
      pos += n;
      copied += n;
    }
    return copied;
  }
};

struct Request {
  WiFiClientSecure tls;
  HTTPClient http;
  // streamBody: ask for HTTP/1.0 so the JSON arrives without chunk framing.
  String get(const String &url, bool streamBody = false) {
    if (WiFi.status() != WL_CONNECTED) return "Wi-Fi not connected";
    if (time(nullptr) < 1700000000) return "Waiting for NTP time";
    tls.useBuiltinCACertBundle();
    tls.setHandshakeTimeout(12);
    http.setConnectTimeout(8000);
    http.setTimeout(15000);
    http.setUserAgent("AeroLights-Cube/" FW_VERSION);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (streamBody) http.useHTTP10(true);
    if (!http.begin(tls,url)) return "HTTPS initialization failed";
    int status = http.GET();
    if (status != HTTP_CODE_OK) return "GitHub HTTP " + String(status);
    return "";
  }
  ~Request() { http.end(); }
};

// On an equal or older version leave url empty, even if an asset is present.
// Parse each asset separately so nested uploader objects never pile up in RAM.
inline String lookupOnce(Release &out, bool includeNotes) {
  Request req;
  String error = req.get(API,true);
  if (error.length()) return error;
  Body body(req.http.getStream());
  JsonDocument assetFilter, doc;
  for (const char *key : {"name","browser_download_url","size","digest"})
    assetFilter[key] = true;
  String tag;
  bool seenAssets = false;
  int depth = 0, c;
  while ((c = body.read()) >= 0) {
    if (isspace(c)) continue;
    if (c == '{' && depth == 0) { depth = 1; continue; }
    if (c == '}' && depth == 1) break;
    if (c == ',') continue;
    if (c != '"') return "Invalid release metadata (UnexpectedToken)";
    String key;
    while ((c = body.read()) >= 0 && c != '"') {
      if (c == '\\' && (c = body.read()) < 0) return "Invalid release metadata (IncompleteInput)";
      if (key.length() < 24) key += char(c);
    }
    while ((c = body.read()) >= 0 && isspace(c)) {}
    if (c != ':') return "Invalid release metadata (UnexpectedToken)";
    while ((c = body.peek()) >= 0 && isspace(c)) body.read();
    if (key == "assets" && body.peek() == '[') {
      seenAssets = true;
      body.read();
      while ((c = body.peek()) >= 0) {
        if (isspace(c) || c == ',') { body.read(); continue; }
        if (c == ']') { body.read(); break; }
        doc.clear();
        auto err = deserializeJson(doc,body,DeserializationOption::Filter(assetFilter));
        if (err) return String("Invalid release metadata (") + err.c_str() + ")";
        if (doc["name"] != ASSET) continue;
        out.url = doc["browser_download_url"] | "";
        out.bytes = doc["size"] | 0U;
        out.digest = doc["digest"] | "";
      }
    } else if (key == "tag_name" || (includeNotes && key == "body")) {
      doc.clear();
      auto err = deserializeJson(doc,body);
      if (err) return String("Invalid release metadata (") + err.c_str() + ")";
      if (key == "tag_name") tag = doc.as<String>();
      else out.notes = doc.as<String>();
    } else {
      // Skip any other top-level value without allocating for it.
      int nested = 0;
      bool inString = false;
      while ((c = body.peek()) >= 0) {
        if (!inString && nested == 0 && (c == ',' || c == '}')) break;
        body.read();
        if (inString) {
          if (c == '\\') body.read();
          else if (c == '"') inString = false;
        } else if (c == '"') inString = true;
        else if (c == '{' || c == '[') ++nested;
        else if (c == '}' || c == ']') --nested;
      }
    }
    if (tag.length() && seenAssets && (!includeNotes || out.notes.length())) break;
  }
  unsigned long parts[3];
  if (!versionParts(tag,parts)) return "Expected a vX.Y.Z release";
  out.tag = tag;
  if (!newer(tag)) { out.url = out.digest = ""; out.bytes = 0; return ""; }
  if (!out.url.length()) return String("Release missing ") + ASSET;
  if (out.url != expectedUrl(tag)) return "Wrong repository or release asset URL";
  const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
  if (!out.bytes || !slot || out.bytes > slot->size) return "Invalid OTA image size";
  if (!out.digest.startsWith("sha256:") || out.digest.length() != 71) return "Missing GitHub SHA-256";
  return "";
}

inline String lookup(Release &out, bool includeNotes = false) {
  String error;
  for (int attempt = 0; attempt < 2; ++attempt) {
    out = Release{};
    error = lookupOnce(out,includeNotes);
    if (!error.startsWith("Invalid release metadata")) return error;
  }
  return error;
}

// Call progress(percent, bytes/sec). Both devices keep their own UI and
// reboot policy. No sketch accepts the other board's binary as a fallback.
template<class Progress>
String install(const Release &release, Progress progress) {
  if (!newer(release.tag) || release.url != expectedUrl(release.tag) || !release.bytes)
    return "Invalid firmware selection";
  Request req;
  String error = req.get(release.url);
  if (error.length()) return error;
  if (req.http.getSize() != int(release.bytes)) return "Unexpected download length";
  if (!Update.begin(release.bytes,U_FLASH)) return Update.errorString();
  mbedtls_sha256_context hash;
  mbedtls_sha256_init(&hash);
  bool ok = mbedtls_sha256_starts(&hash,0) == 0;
  NetworkClient &stream = req.http.getStream();
  uint8_t buffer[1024], digest[32];
  size_t count = 0;
  uint32_t started = millis(), last = started;
  while (ok && count < release.bytes) {
    if (millis()-last > 15000) { ok = false; break; }
    if (!stream.available()) {
      if (!stream.connected()) { ok = false; break; }
      delay(2);
      continue;
    }
    int n = stream.read(buffer,min(sizeof(buffer),release.bytes-count));
    if (n <= 0) { delay(2); continue; }
    ok = mbedtls_sha256_update(&hash,buffer,n) == 0 && Update.write(buffer,n) == size_t(n);
    count += n;
    last = millis();
    progress(int(count*99/release.bytes),int(uint64_t(count)*1000/(last-started+1)));
  }
  ok = ok && mbedtls_sha256_finish(&hash,digest) == 0;
  mbedtls_sha256_free(&hash);
  if (!ok) { Update.abort(); return "Firmware transfer interrupted"; }
  char hex[65];
  for (int i=0; i<32; ++i) snprintf(hex+2*i,3,"%02x",digest[i]);
  if (release.digest != String("sha256:")+hex) {
    Update.abort();
    return "Firmware checksum mismatch";
  }
  if (!Update.end()) return Update.errorString();
  progress(100,0);
  return "";
}
} // namespace AeroOTA
