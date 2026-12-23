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
#define FW_VERSION "2.5.3"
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
inline String lookup(Release &out, bool includeNotes = false) {
  out = Release{};
  JsonDocument filter, doc;
  filter["tag_name"] = true;
  if (includeNotes) filter["body"] = true;
  for (const char *key : {"name","browser_download_url","size","digest"})
    filter["assets"][0][key] = true;
  // A truncated or low-memory read is usually transient: try once more.
  DeserializationError parsed = DeserializationError::InvalidInput;
  for (int attempt = 0; attempt < 2 && parsed; ++attempt) {
    Request req;
    String error = req.get(API,true);
    if (error.length()) return error;
    doc.clear();
    Body body(req.http.getStream());
    parsed = deserializeJson(doc,body,DeserializationOption::Filter(filter));
  }
  if (parsed) return String("Invalid release metadata (") + parsed.c_str() + ")";
  String tag = doc["tag_name"] | "";
  unsigned long parts[3];
  if (!versionParts(tag,parts)) return "Expected a vX.Y.Z release";
  if (includeNotes) out.notes = doc["body"] | "";
  out.tag = tag;
  if (!newer(tag)) return "";
  for (JsonObjectConst asset : doc["assets"].as<JsonArrayConst>()) {
    if (asset["name"] != ASSET) continue;
    String url = asset["browser_download_url"] | "";
    if (url != expectedUrl(tag)) return "Wrong repository or release asset URL";
    size_t size = asset["size"] | 0U;
    const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
    if (!size || !slot || size > slot->size) return "Invalid OTA image size";
    String digest = asset["digest"] | "";
    if (!digest.startsWith("sha256:") || digest.length() != 71) return "Missing GitHub SHA-256";
    out.bytes = size;
    out.digest = digest;
    out.url = url;
    return "";
  }
  return String("Release missing ") + ASSET;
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
