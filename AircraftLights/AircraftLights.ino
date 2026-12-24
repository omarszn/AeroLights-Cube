#include <WiFi.h>
#include <WebServer.h>
#include <WiFiUdp.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <string.h>
#include <strings.h>
#include "esp_private/brownout.h"
#include "WebPages.h"

// ==================================================
// 1. WIFI / SETUP PORTAL
// ==================================================
// No router credentials in firmware. Users join the ESP32 soft-AP once, pick their
// network from a scan, save to NVS (survives OTA). Placeholder strings only:
const char* WIFI_SSID_PLACEHOLDER = "";  // never baked into NVS automatically
const char* WIFI_PASS_PLACEHOLDER = "";
// Open setup hotspot (no password) so Windows/phones list it easily.
// Hold the BOOT button ~2s at power-on to force this portal (clears saved Wi‑Fi).
const char* SETUP_AP_SSID = "AircraftLights-Setup";
const char* SETUP_AP_PASS = "";            // open AP
const int   PIN_BOOT_BTN  = 0;             // ESP32-S3 BOOT button (active LOW)
const char* MDNS_HOST     = "aircraftlights";
const unsigned int UDP_PORT = 4210;
const byte DNS_PORT = 53;

char wifiSsid[33] = {0};
char wifiPass[65] = {0};
bool wifiConfigured = false;  // NVS has a saved router network
bool setupMode = false;       // serving captive setup portal
uint32_t portalTeardownAt = 0;

DNSServer dnsServer;

// ==================================================
// 1b. GITHUB OTA (opt-in online updates from Releases)
// ==================================================
// Default is local-only (air-gapped): no GitHub contact unless the user
// disables Local only in Settings. Manual .bin upload always works offline.
#include <AeroLightsOTA.h>
#ifndef CONFIG_IDF_TARGET_ESP32S3
#error "AircraftLights needs an ESP32-S3"
#endif
const char* GH_OWNER = AERO_OWNER;
const char* GH_REPO = AERO_PROJECT;
const uint32_t GH_CHECK_INTERVAL_MS = 6UL * 60UL * 60UL * 1000UL; // every 6 hours
const uint32_t GH_FIRST_CHECK_MS    = 90UL * 1000UL;              // first check ~90s after boot

// ==================================================
// 2. GPIO PIN DEFINITIONS (MOSFET CHANNELS)
// ==================================================
const int PIN_NAV_L    = 4; // Left Red Nav (6.8 Ohm)
const int PIN_NAV_R    = 5; // Right Green Nav (4.7 Ohm)
const int PIN_STROBE_L = 6; // Left White Strobe (4.7 Ohm)
const int PIN_STROBE_R = 7; // Right White Strobe (4.7 Ohm)
const int PIN_BEACON   = 8; // Top Red Beacon (6.8 Ohm)

const uint32_t PWM_FREQ = 5000;
const uint8_t  PWM_RES  = 8; // 0..255

// ==================================================
// 3. PERSISTENT STATE, BRIGHTNESS & TIMING
// ==================================================
WebServer server(80);
WiFiUDP udp;
Preferences prefs;

int cfgMan  = 1;
int cfgNav  = 1;
int cfgBcn  = 1;
int cfgStr  = 1;
int cfgSync = 1;
int cfgAlt  = 0;
int cfgMtim = 0;

// Default timing ≈ Boeing: single strobe pulse + independent beacon (~50-60 FPM)
int cfgCnt  = 1;
int cfgSc   = 1200;
int cfgSp   = 50;
int cfgBc2  = 1000;
int cfgBp   = 90;

int cfgNl   = 80;
int cfgNr   = 80;
int cfgSl   = 100;
int cfgSr   = 100;
int cfgBc   = 90;
int cfgCap  = 85;
int cfgGhLocal = 1;      // 1 = air-gapped: never contact GitHub (default)
int cfgGhAutoCheck = 0;  // periodic GitHub check (requires Local only OFF)
int cfgGhAutoUpdate = 0; // auto-download+flash when newer (requires auto-check)
int cfgLag = 0;          // browser live-preview delay vs physical LEDs (ms)
char cfgAcft[24] = "";   // Aircraft library id (UDP Auto / dropdown)

bool flashDirty = false;
uint32_t lastChangeMs = 0;
bool otaBusy = false;
bool otaReady = false;
uint32_t lastGhCheckMs = 0;
bool ghFirstCheckDone = false;
String ghLastMsg = "Local only - online updates disabled";
String ghRemoteVersion = "";
String ghReleaseNotes = "";
volatile int otaPercent = -1;          // -1 idle, 0..100 in progress
volatile int otaSpeedBps = 0;          // download throughput (bytes/sec)
char otaPhaseBuf[40] = "Idle";
volatile bool otaTaskActive = false;

// Core 3.x pin-based LEDC API (matches ledcAttach / ledcWrite used below)
void allLedsOff() {
  ledcWrite(PIN_NAV_L, 0);
  ledcWrite(PIN_NAV_R, 0);
  ledcWrite(PIN_STROBE_L, 0);
  ledcWrite(PIN_STROBE_R, 0);
  ledcWrite(PIN_BEACON, 0);
}

bool githubConfigured() {
  return GH_OWNER && GH_REPO
      && strcmp(GH_OWNER, "YOUR_GITHUB_USER") != 0
      && strlen(GH_OWNER) > 0
      && strlen(GH_REPO) > 0;
}

#include "LightingOTA.h"

// Lighting prefs only - never writes Wi‑Fi keys (OTA-safe for each user's network)
void savePrefs() {
  prefs.begin("acft_lights", false);
  prefs.putInt("man",  cfgMan);
  prefs.putInt("nav",  cfgNav);
  prefs.putInt("bcn",  cfgBcn);
  prefs.putInt("str",  cfgStr);
  prefs.putInt("sync", cfgSync);
  prefs.putInt("alt",  cfgAlt);
  prefs.putInt("mtim", cfgMtim);
  prefs.putInt("cnt",  cfgCnt);
  prefs.putInt("sc",   cfgSc);
  prefs.putInt("sp",   cfgSp);
  prefs.putInt("bc2",  cfgBc2);
  prefs.putInt("bp",   cfgBp);
  prefs.putInt("nl",   cfgNl);
  prefs.putInt("nr",   cfgNr);
  prefs.putInt("sl",   cfgSl);
  prefs.putInt("sr",   cfgSr);
  prefs.putInt("bc",   cfgBc);
  prefs.putInt("cap",  cfgCap);
  prefs.putInt("ghlag", cfgGhLocal);
  prefs.putInt("ghchk", cfgGhAutoCheck);
  prefs.putInt("ghupd", cfgGhAutoUpdate);
  prefs.putInt("plag",  cfgLag);
  prefs.putString("acft", cfgAcft);
  prefs.end();
  flashDirty = false;
}

void saveWifiCreds() {
  prefs.begin("acft_lights", false);
  prefs.putString("wifi_ssid", wifiSsid);
  prefs.putString("wifi_pass", wifiPass);
  prefs.putBool("wifi_ok", true);
  prefs.end();
  wifiConfigured = (wifiSsid[0] != '\0');
  Serial.printf("Wi-Fi creds saved to NVS (SSID=%s) - survives OTA\n", wifiSsid);
}

void clearWifiCreds() {
  wifiSsid[0] = 0;
  wifiPass[0] = 0;
  wifiConfigured = false;
  prefs.begin("acft_lights", false);
  prefs.remove("wifi_ssid");
  prefs.remove("wifi_pass");
  prefs.putBool("wifi_ok", false);
  prefs.end();
  Serial.println("Wi-Fi creds cleared from NVS");
}

void loadWifiCreds() {
  // Intentionally ignore WIFI_*_PLACEHOLDER - credentials only come from the setup portal / NVS
  (void)WIFI_SSID_PLACEHOLDER;
  (void)WIFI_PASS_PLACEHOLDER;

  prefs.begin("acft_lights", true);
  bool have = prefs.getBool("wifi_ok", false);
  String ss = prefs.getString("wifi_ssid", "");
  String pw = prefs.getString("wifi_pass", "");
  prefs.end();

  wifiSsid[0] = 0;
  wifiPass[0] = 0;
  wifiConfigured = false;

  if (have && ss.length() > 0) {
    ss.toCharArray(wifiSsid, sizeof(wifiSsid));
    pw.toCharArray(wifiPass, sizeof(wifiPass));
    wifiConfigured = true;
    Serial.printf("Wi-Fi loaded from NVS: %s\n", wifiSsid);
  } else {
    Serial.println("No Wi-Fi in NVS - setup portal required");
  }
}

void loadPrefs() {
  prefs.begin("acft_lights", true);
  cfgMan  = prefs.getInt("man",  cfgMan);
  cfgNav  = prefs.getInt("nav",  cfgNav);
  cfgBcn  = prefs.getInt("bcn",  cfgBcn);
  cfgStr  = prefs.getInt("str",  cfgStr);
  cfgSync = prefs.getInt("sync", cfgSync);
  cfgAlt  = prefs.getInt("alt",  cfgAlt);
  cfgMtim = prefs.getInt("mtim", cfgMtim);
  cfgCnt  = prefs.getInt("cnt",  cfgCnt);
  cfgSc   = prefs.getInt("sc",   cfgSc);
  cfgSp   = prefs.getInt("sp",   cfgSp);
  cfgBc2  = prefs.getInt("bc2",  cfgBc2);
  cfgBp   = prefs.getInt("bp",   cfgBp);
  cfgNl   = prefs.getInt("nl",   cfgNl);
  cfgNr   = prefs.getInt("nr",   cfgNr);
  cfgSl   = prefs.getInt("sl",   cfgSl);
  cfgSr   = prefs.getInt("sr",   cfgSr);
  cfgBc   = prefs.getInt("bc",   cfgBc);
  cfgCap  = prefs.getInt("cap",  cfgCap);
  // Secure defaults: local-only. Old "ghauto" is ignored so devices stay air-gapped
  // until the user explicitly enables online updates in Settings.
  cfgGhLocal = prefs.getInt("ghlag", 1) ? 1 : 0;
  cfgGhAutoCheck = prefs.getInt("ghchk", 0) ? 1 : 0;
  cfgGhAutoUpdate = prefs.getInt("ghupd", 0) ? 1 : 0;
  cfgLag = constrain(prefs.getInt("plag", cfgLag), 0, 1000);
  {
    String a = prefs.getString("acft", "");
    a.toCharArray(cfgAcft, sizeof(cfgAcft));
    cfgAcft[sizeof(cfgAcft) - 1] = 0;
  }
  if (cfgGhLocal) {
    cfgGhAutoCheck = 0;
    cfgGhAutoUpdate = 0;
    ghLastMsg = "Local only - online updates disabled";
  } else if (!cfgGhAutoCheck) {
    cfgGhAutoUpdate = 0;
    ghLastMsg = "Not checked yet";
  } else {
    ghLastMsg = "Auto-check enabled";
  }
  prefs.end();
  loadWifiCreds();
}

bool isBurstActive(uint32_t phase, uint32_t offset, uint32_t pulse, uint32_t gap, int count) {
  if (phase < offset) return false;
  uint32_t rel = phase - offset;
  uint32_t step = pulse + gap;
  for (int i = 0; i < count; i++) {
    uint32_t start = (uint32_t)i * step;
    if (rel >= start && rel < start + pulse) return true;
  }
  return false;
}

void updateLightingPattern(uint32_t nowMs) {
  float cap = constrain(cfgCap, 10, 100) / 100.0f;
  auto toDuty = [&](int pct) -> uint8_t {
    return (uint8_t)lroundf((constrain(pct, 0, 100) * cap / 100.0f) * 255.0f);
  };

  int pNavL = cfgNav ? cfgNl : 0;
  int pNavR = cfgNav ? cfgNr : 0;

  int pStrL = 0;
  int pStrR = 0;

  uint32_t sc     = (uint32_t)max(200, cfgSc);
  uint32_t sp     = (uint32_t)max(10, cfgSp);
  uint32_t gap    = (uint32_t)lroundf(sp * 1.1f);
  uint32_t half   = sc / 2;
  uint32_t sPhase = nowMs % sc;

  bool burst1 = isBurstActive(sPhase, 0, sp, gap, cfgCnt);
  bool burst2 = isBurstActive(sPhase, half, sp, gap, cfgCnt);

  if (cfgStr) {
    if (burst1) pStrL = cfgSl;
    if (cfgSync ? burst1 : burst2) pStrR = cfgSr;
  }

  uint32_t bc = (uint32_t)max(200, cfgBc2);
  uint32_t bp = (uint32_t)max(10, cfgBp);
  bool bOn = false;

  if (cfgBcn) {
    if (cfgSync && cfgAlt && cfgStr) {
      uint32_t burstEnd = ((uint32_t)cfgCnt * sp) + ((uint32_t)max(0, cfgCnt - 1) * gap);
      uint32_t bcnStart = max(half, burstEnd + gap);
      bOn = !burst1 && (sPhase >= bcnStart && sPhase < bcnStart + bp);
    } else {
      bOn = ((nowMs % bc) < bp);
    }
  }
  int pBcn = bOn ? cfgBc : 0;

  ledcWrite(PIN_NAV_L,    toDuty(pNavL));
  ledcWrite(PIN_NAV_R,    toDuty(pNavR));
  ledcWrite(PIN_STROBE_L, toDuty(pStrL));
  ledcWrite(PIN_STROBE_R, toDuty(pStrR));
  ledcWrite(PIN_BEACON,   toDuty(pBcn));
}

String configJson() {
  String s = "{";
  s += "\"man\":"  + String(cfgMan)  + ",";
  s += "\"nav\":"  + String(cfgNav)  + ",";
  s += "\"bcn\":"  + String(cfgBcn)  + ",";
  s += "\"str\":"  + String(cfgStr)  + ",";
  s += "\"sync\":" + String(cfgSync) + ",";
  s += "\"alt\":"  + String(cfgAlt)  + ",";
  s += "\"mtim\":" + String(cfgMtim) + ",";
  s += "\"cnt\":"  + String(cfgCnt)  + ",";
  s += "\"sc\":"   + String(cfgSc)   + ",";
  s += "\"sp\":"   + String(cfgSp)   + ",";
  s += "\"bc2\":"  + String(cfgBc2)  + ",";
  s += "\"bp\":"   + String(cfgBp)   + ",";
  s += "\"nl\":"   + String(cfgNl)   + ",";
  s += "\"nr\":"   + String(cfgNr)   + ",";
  s += "\"sl\":"   + String(cfgSl)   + ",";
  s += "\"sr\":"   + String(cfgSr)   + ",";
  s += "\"bc\":"   + String(cfgBc)   + ",";
  s += "\"cap\":"  + String(cfgCap)  + ",";
  s += "\"ghlocal\":" + String(cfgGhLocal) + ",";
  s += "\"ghchk\":" + String(cfgGhAutoCheck) + ",";
  s += "\"ghupd\":" + String(cfgGhAutoUpdate) + ",";
  s += "\"lag\":" + String(cfgLag) + ",";
  s += "\"acft\":\"" + String(cfgAcft) + "\",";
  s += "\"fw\":\"" + String(FW_VERSION) + "\",";
  s += "\"ghok\":" + String(githubConfigured() ? 1 : 0) + ",";
  s += "\"now\":" + String(millis());
  s += "}";
  return s;
}

String jsonEscape(String in) {
  in.replace("\\", "\\\\");
  in.replace("\"", "'");
  in.replace("\r", "");
  in.replace("\n", "\\n");
  return in;
}

String ghStatusJson() {
  bool newer = AeroOTA::newer(ghRemoteVersion);
  String s = "{";
  s += "\"fw\":\"" + jsonEscape(String(FW_VERSION)) + "\",";
  s += "\"remote\":\"" + jsonEscape(ghRemoteVersion) + "\",";
  s += "\"msg\":\"" + jsonEscape(ghLastMsg) + "\",";
  s += "\"notes\":\"" + jsonEscape(ghReleaseNotes) + "\",";
  s += "\"newer\":" + String(newer ? 1 : 0) + ",";
  s += "\"busy\":" + String((otaBusy || otaTaskActive) ? 1 : 0) + ",";
  s += "\"pct\":" + String((int)otaPercent) + ",";
  s += "\"bps\":" + String((int)otaSpeedBps) + ",";
  s += "\"phase\":\"" + jsonEscape(String(otaPhaseBuf)) + "\",";
  s += "\"local\":" + String(cfgGhLocal) + ",";
  s += "\"autocheck\":" + String(cfgGhAutoCheck) + ",";
  s += "\"autoupdate\":" + String(cfgGhAutoUpdate) + ",";
  s += "\"ok\":" + String(githubConfigured() ? 1 : 0) + ",";
  s += "\"owner\":\"" + jsonEscape(String(GH_OWNER)) + "\",";
  s += "\"repo\":\"" + jsonEscape(String(GH_REPO)) + "\"";
  s += "}";
  return s;
}

String stateJson() {
  String s = "{";
  s += "\"nav\":" + String(cfgNav) + ",";
  s += "\"bcn\":" + String(cfgBcn) + ",";
  s += "\"str\":" + String(cfgStr) + ",";
  s += "\"now\":" + String(millis()) + ",";
  s += "\"man\":" + String(cfgMan) + ",";
  s += "\"sync\":" + String(cfgSync) + ",";
  s += "\"alt\":" + String(cfgAlt) + ",";
  s += "\"mtim\":" + String(cfgMtim) + ",";
  s += "\"cnt\":" + String(cfgCnt) + ",";
  s += "\"sc\":" + String(cfgSc) + ",";
  s += "\"sp\":" + String(cfgSp) + ",";
  s += "\"bc2\":" + String(cfgBc2) + ",";
  s += "\"bp\":" + String(cfgBp) + ",";
  s += "\"acft\":\"" + String(cfgAcft) + "\"";
  s += "}";
  return s;
}

template <size_t N>
void sendPage(const uint8_t (&page)[N]) {
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html", (PGM_P)page, N);
}

void handleRoot() {
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  if (setupMode) {
    sendPage(SETUP_HTML_GZ);
  } else {
    sendPage(INDEX_HTML_GZ);
  }
}

String portalHomeUrl() {
  return String("http://") + WiFi.softAPIP().toString() + "/";
}

void sendSetupPortalPage() {
  server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.sendHeader("Expires", "-1");
  sendPage(SETUP_HTML_GZ);
}

// OS captive-portal probes (Windows “Sign in to network”, Android, iOS)
void handleCaptivePortal() {
  if (!setupMode) {
    server.send(404, "text/plain", "Not found");
    return;
  }

  String uri = server.uri();
  String host = server.hostHeader();
  uri.toLowerCase();
  host.toLowerCase();

  // Windows WPAD probing - 404 avoids request floods
  if (uri.indexOf("wpad") >= 0) {
    server.send(404, "text/plain", "Not found");
    return;
  }

  // Always prefer serving the setup page (200 HTML) so the captive browser shows our UI.
  // 302 to external hosts (msn / logout.net) fails when the PC still has Ethernet/other Wi‑Fi.
  // Windows NCSI / Android / Apple / MSN wispr / any other path → setup page.
  sendSetupPortalPage();
}

void handleWpad() {
  server.send(404, "text/plain", "Not found");
}

void handleUpdateGet() {
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  sendPage(UPDATE_HTML_GZ);
}

void handleUpdatePost() {
  if (otaTaskActive) {
    server.send(409, "text/plain", "Online update already running");
    return;
  }
  server.sendHeader("Connection", "close");
  server.sendHeader("Cache-Control", "no-store");
  if (Update.hasError()) {
    server.send(500, "text/plain", "FAIL");
    otaBusy = false;
  } else {
    server.send(200, "text/plain", "OK");
    delay(500);
    ESP.restart();
  }
}

void handleUpdateUpload() {
  if (otaTaskActive) return;
  HTTPUpload& upload = server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    otaBusy = true;
    allLedsOff();
    Serial.printf("OTA Web: start %s\n", upload.filename.c_str());
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (Update.end(true)) {
      Serial.printf("OTA Web: success %u bytes\n", upload.totalSize);
    } else {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    otaBusy = false;
    Serial.println("OTA Web: aborted");
  }
}

void handleWifiStatus() {
  prefs.begin("acft_lights", true);
  bool nvs = prefs.getBool("wifi_ok", false);
  prefs.end();
  bool connected = (!setupMode && WiFi.status() == WL_CONNECTED);
  String ip = connected ? WiFi.localIP().toString() : "";
  String s = "{";
  s += "\"ssid\":\"" + jsonEscape(String(wifiSsid)) + "\",";
  s += "\"ip\":\"" + jsonEscape(ip) + "\",";
  s += "\"connected\":" + String(connected ? 1 : 0) + ",";
  s += "\"rssi\":" + String(connected ? WiFi.RSSI() : 0) + ",";
  s += "\"nvs\":" + String(nvs ? 1 : 0) + ",";
  s += "\"setup\":" + String(setupMode ? 1 : 0);
  s += "}";
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", s);
}

void handleWifiScan() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  // Scanning needs STA radio; keep AP up via AP_STA
  if (WiFi.getMode() == WIFI_MODE_AP) {
    WiFi.mode(WIFI_AP_STA);
    delay(150);
  }
  int n = WiFi.scanNetworks(/*async=*/false, /*hidden=*/false);
  int idx[32];
  int count = constrain(n, 0, 32);
  for (int i = 0; i < count; i++) idx[i] = i;
  for (int i = 0; i < count; i++) {
    for (int j = i + 1; j < count; j++) {
      if (WiFi.RSSI(idx[j]) > WiFi.RSSI(idx[i])) {
        int t = idx[i]; idx[i] = idx[j]; idx[j] = t;
      }
    }
  }

  String s = "{\"networks\":[";
  bool first = true;
  for (int k = 0; k < count; k++) {
    int i = idx[k];
    String name = WiFi.SSID(i);
    if (name.length() == 0) continue;
    if (!first) s += ",";
    first = false;
    s += "{\"ssid\":\"" + jsonEscape(name) + "\",";
    s += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    s += "\"secure\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? 1 : 0) + "}";
  }
  s += "]}";
  WiFi.scanDelete();
  server.send(200, "application/json", s);
}

// Setup-portal connect: save NVS, join router while AP stays up, then schedule AP teardown
void handleWifiConnect() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  if (!server.hasArg("ssid")) {
    server.send(400, "application/json", "{\"ok\":0,\"msg\":\"ssid required\"}");
    return;
  }
  String ss = server.arg("ssid");
  ss.trim();
  if (ss.length() == 0 || ss.length() > 32) {
    server.send(200, "application/json", "{\"ok\":0,\"msg\":\"invalid ssid\"}");
    return;
  }
  String pw = server.hasArg("pass") ? server.arg("pass") : "";
  if (pw.length() > 64) {
    server.send(200, "application/json", "{\"ok\":0,\"msg\":\"password too long\"}");
    return;
  }
  ss.toCharArray(wifiSsid, sizeof(wifiSsid));
  pw.toCharArray(wifiPass, sizeof(wifiPass));
  saveWifiCreds();

  // Keep setup AP alive while joining the router
  WiFi.mode(WIFI_AP_STA);
  delay(100);
  WiFi.setSleep(false);
  WiFi.begin(wifiSsid, wifiPass);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 25000) {
    delay(250);
    yield();
    server.handleClient();
  }

  if (WiFi.status() != WL_CONNECTED) {
    server.send(200, "application/json", "{\"ok\":0,\"msg\":\"Could not join that network - check password / signal\"}");
    return;
  }

  String ip = WiFi.localIP().toString();
  String s = "{";
  s += "\"ok\":1,";
  s += "\"ssid\":\"" + jsonEscape(String(wifiSsid)) + "\",";
  s += "\"ip\":\"" + ip + "\",";
  s += "\"mdns\":\"http://" + String(MDNS_HOST) + ".local/\"";
  s += "}";
  server.send(200, "application/json", s);
  portalTeardownAt = millis() + 3500;
  Serial.printf("Joined %s (%s) - portal teardown scheduled\n", wifiSsid, ip.c_str());
}

// Change Wi‑Fi while already online (from /update) → save + reboot
void handleWifiSave() {
  if (!server.hasArg("ssid")) {
    server.send(400, "application/json", "{\"ok\":0,\"msg\":\"ssid required\"}");
    return;
  }
  String ss = server.arg("ssid");
  ss.trim();
  if (ss.length() == 0 || ss.length() > 32) {
    server.send(400, "application/json", "{\"ok\":0,\"msg\":\"invalid ssid\"}");
    return;
  }
  String pw = server.hasArg("pass") ? server.arg("pass") : "";
  ss.toCharArray(wifiSsid, sizeof(wifiSsid));
  if (pw.length() > 0) {
    if (pw.length() > 64) {
      server.send(400, "application/json", "{\"ok\":0,\"msg\":\"password too long\"}");
      return;
    }
    pw.toCharArray(wifiPass, sizeof(wifiPass));
  }
  saveWifiCreds();

  String s = "{\"ok\":1,\"ssid\":\"" + jsonEscape(String(wifiSsid)) + "\"}";
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Connection", "close");
  server.send(200, "application/json", s);
  delay(400);
  ESP.restart();
}

void handleWifiForget() {
  clearWifiCreds();
  server.sendHeader("Connection", "close");
  server.send(200, "application/json", "{\"ok\":1}");
  delay(400);
  ESP.restart();
}

void startLanServices() {
  if (MDNS.begin(MDNS_HOST)) {
    Serial.printf("mDNS: http://%s.local/\n", MDNS_HOST);
  }
  ArduinoOTA.setHostname(MDNS_HOST);
  ArduinoOTA.onStart([]() {
    otaBusy = true;
    allLedsOff();
    Serial.println("ArduinoOTA: start - LEDs off");
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("\nArduinoOTA: end");
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    if (total == 0) return;
    Serial.printf("ArduinoOTA: %u%%\r", (progress * 100) / total);
  });
  ArduinoOTA.onError([](ota_error_t error) {
    otaBusy = false;
    Serial.printf("ArduinoOTA error[%u]\n", error);
  });
  ArduinoOTA.begin();
  otaReady = true;
  Serial.println("ArduinoOTA: ready (Tools > Port > Network ports)");
}

void startSetupPortal() {
  setupMode = true;
  otaReady = false;
  portalTeardownAt = 0;

  Serial.println("Starting setup SoftAP…");

  // Safe bring-up order for ESP32-S3 (avoid disconnect/udp before WiFi driver exists)
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  delay(200);
  WiFi.mode(WIFI_AP);
  delay(200);
  WiFi.setSleep(false);

  // 4.3.2.1 is a common SoftAP captive-portal IP (works better with OS sign-in sheets than 192.168.4.1)
  IPAddress portalIp(4, 3, 2, 1);
  IPAddress gateway(4, 3, 2, 1);
  IPAddress subnet(255, 255, 255, 0);
  WiFi.softAPConfig(portalIp, gateway, subnet);

  // Open AP (no password). Do not call disconnect(true) before this - it crashes on S3.
  bool ok = WiFi.softAP(SETUP_AP_SSID);
  delay(400);
  if (!ok) {
    Serial.println("softAP() returned false - retry once");
    delay(300);
    ok = WiFi.softAP(SETUP_AP_SSID);
    delay(400);
  }

  // DHCP option 114 → portal URL (Arduino-ESP32 3.3+ / IDF 5.4.2+). Prefer this over MSN/wispr.
#if defined(ESP_ARDUINO_VERSION) && (ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 0))
  if (WiFi.AP.enableDhcpCaptivePortal()) {
    Serial.println("DHCP captive portal (opt 114) enabled");
  }
#endif

  dnsServer.stop();
  dnsServer.setTTL(0);
  dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  // "*" → every hostname (including msn.com) resolves to SoftAP IP when SoftAP is the only path
  dnsServer.start(DNS_PORT, "*", portalIp);

  ledcWrite(PIN_BEACON, 40);

  Serial.println("========================================");
  Serial.printf("SETUP HOTSPOT: %s  (open / no password)\n", SETUP_AP_SSID);
  Serial.println("Windows should show:  Sign in to network");
  Serial.printf("Or open manually:     http://%s/\n", WiFi.softAPIP().toString().c_str());
  Serial.printf("softAP ok=%d  IP=%s\n", ok ? 1 : 0, WiFi.softAPIP().toString().c_str());
  Serial.println("If browser opens real MSN: disable Ethernet / other Wi-Fi first.");
  Serial.println("========================================");
}

void teardownSetupPortal() {
  if (!setupMode && portalTeardownAt == 0) return;
  portalTeardownAt = 0;
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  delay(100);
  WiFi.mode(WIFI_STA);
  setupMode = false;
  Serial.println("Setup hotspot closed");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("STA IP: http://%s/\n", WiFi.localIP().toString().c_str());
    startLanServices();
  }
}

void handleGhStatus() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", ghStatusJson());
}

void handleGhPrefs() {
  bool touched = false;
  bool enableAutoUpdate = false;
  if (server.hasArg("local")) {
    cfgGhLocal = server.arg("local").toInt() ? 1 : 0;
    touched = true;
  }
  if (server.hasArg("check")) {
    cfgGhAutoCheck = server.arg("check").toInt() ? 1 : 0;
    touched = true;
  }
  if (server.hasArg("update")) {
    cfgGhAutoUpdate = server.arg("update").toInt() ? 1 : 0;
    touched = true;
    if (cfgGhAutoUpdate) enableAutoUpdate = true;
  }
  if (touched) {
    if (cfgGhLocal) {
      cfgGhAutoCheck = 0;
      cfgGhAutoUpdate = 0;
      ghRemoteVersion = "";
      ghReleaseNotes = "";
      ghLastMsg = "Local only - online updates disabled";
      ghFirstCheckDone = false;
      enableAutoUpdate = false;
    } else {
      if (!cfgGhAutoCheck) {
        cfgGhAutoUpdate = 0;
        enableAutoUpdate = false;
      }
      if (ghLastMsg.indexOf("Local only") >= 0) ghLastMsg = "Not checked yet";
    }
    flashDirty = true;
    lastChangeMs = millis();
  }

  // Turning Auto-update ON: check now and install immediately if newer
  if (enableAutoUpdate && !cfgGhLocal && !otaTaskActive
      && githubConfigured() && WiFi.status() == WL_CONNECTED) {
    lastGhCheckMs = millis();
    ghFirstCheckDone = true;
    checkGithubOta(true);
  }

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", ghStatusJson());
}

void handleGhCheck() {
  if (cfgGhLocal) {
    ghLastMsg = "Local only - online updates disabled";
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", ghStatusJson());
    return;
  }
  // Auto-update forces install on any check (manual or scheduled)
  bool apply = (server.hasArg("apply") && server.arg("apply").toInt() != 0) || (cfgGhAutoUpdate != 0);
  lastGhCheckMs = millis();
  ghFirstCheckDone = true;
  if (otaTaskActive) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", ghStatusJson());
    return;
  }
  checkGithubOta(apply);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", ghStatusJson());
}

void handleGhProgress() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", ghStatusJson());
}

void handleConfig() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", configJson());
}

void handleState() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", stateJson());
}

bool applyAircraftPreset(const char* name);

void handleSet() {
  if (server.hasArg("man"))  cfgMan  = server.arg("man").toInt() ? 1 : 0;
  if (server.hasArg("nav"))  cfgNav  = server.arg("nav").toInt() ? 1 : 0;
  if (server.hasArg("bcn"))  cfgBcn  = server.arg("bcn").toInt() ? 1 : 0;
  if (server.hasArg("str"))  cfgStr  = server.arg("str").toInt() ? 1 : 0;
  if (server.hasArg("sync")) cfgSync = server.arg("sync").toInt() ? 1 : 0;
  if (server.hasArg("alt"))  cfgAlt  = server.arg("alt").toInt() ? 1 : 0;
  if (server.hasArg("mtim")) cfgMtim = server.arg("mtim").toInt() ? 1 : 0;

  if (server.hasArg("cnt"))  cfgCnt  = constrain(server.arg("cnt").toInt(), 1, 10);
  if (server.hasArg("sc"))   cfgSc   = constrain(server.arg("sc").toInt(), 600, 2500);
  if (server.hasArg("sp"))   cfgSp   = constrain(server.arg("sp").toInt(), 15, 150);
  if (server.hasArg("bc2"))  cfgBc2  = constrain(server.arg("bc2").toInt(), 500, 2200);
  if (server.hasArg("bp"))   cfgBp   = constrain(server.arg("bp").toInt(), 30, 200);

  if (server.hasArg("nl"))   cfgNl   = constrain(server.arg("nl").toInt(), 0, 100);
  if (server.hasArg("nr"))   cfgNr   = constrain(server.arg("nr").toInt(), 0, 100);
  if (server.hasArg("sl"))   cfgSl   = constrain(server.arg("sl").toInt(), 0, 100);
  if (server.hasArg("sr"))   cfgSr   = constrain(server.arg("sr").toInt(), 0, 100);
  if (server.hasArg("bc"))   cfgBc   = constrain(server.arg("bc").toInt(), 0, 100);
  if (server.hasArg("cap"))  cfgCap  = constrain(server.arg("cap").toInt(), 30, 100);
  if (server.hasArg("lag"))  cfgLag  = constrain(server.arg("lag").toInt(), 0, 1000);
  if (server.hasArg("acft")) {
    String name = server.arg("acft");
    name.trim();
    if (name.length() == 0) {
      cfgAcft[0] = 0;
    } else if (!applyAircraftPreset(name.c_str())) {
      // Unknown id: keep timing from query args, remember label if it fits
      strncpy(cfgAcft, name.c_str(), sizeof(cfgAcft) - 1);
      cfgAcft[sizeof(cfgAcft) - 1] = 0;
    }
  }

  flashDirty = true;
  lastChangeMs = millis();
  updateLightingPattern(millis());

  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", String("{\"ok\":1,\"now\":") + millis() + "}");
}

struct AcftPreset {
  const char* name;
  int sync;
  int alt;
  int cnt;
  int sc;
  int sp;
  int bc2;
  int bp;
};

// Keep in sync with dashboard AIRCRAFT library in web/index.html
static const AcftPreset ACFT_PRESETS[] = {
  // Families
  {"boeing",   1, 0, 1, 1200, 50, 1000, 90},
  {"airbus",   1, 1, 2, 1100, 45, 1100, 100},
  {"embraer",  1, 0, 2, 1200, 50, 1000, 90},
  {"cessna",   0, 0, 1, 1200, 60, 1200, 100},
  {"comet",    1, 0, 4, 1400, 35, 1100, 90},
  {"bizjet",   1, 1, 2, 1000, 40, 1000, 80},
  // Boeing
  {"b737",     1, 0, 1, 1200, 50, 1000, 90},
  {"b747",     1, 0, 1, 1250, 55, 1050, 95},
  {"b757",     1, 0, 1, 1200, 50, 1000, 90},
  {"b767",     1, 0, 1, 1200, 50, 1000, 90},
  {"b777",     1, 0, 1, 1150, 50, 1000, 90},
  {"b787",     1, 0, 1, 1100, 45,  950, 85},
  // Airbus
  {"a220",     1, 1, 2, 1150, 45, 1150, 95},
  {"a320",     1, 1, 2, 1100, 45, 1100, 100},
  {"a330",     1, 1, 2, 1100, 45, 1100, 100},
  {"a350",     1, 1, 2, 1050, 40, 1050, 95},
  {"a380",     1, 1, 2, 1100, 45, 1100, 100},
  // Regional
  {"e170",     1, 0, 2, 1200, 50, 1000, 90},
  {"crj",      1, 0, 2, 1150, 45, 1000, 90},
  {"dash8",    1, 0, 1, 1200, 55, 1100, 95},
  {"atr",      1, 0, 1, 1250, 55, 1150, 95},
  {"md80",     1, 0, 1, 1200, 50, 1000, 90},
  // Bizjet
  {"citation", 1, 1, 2, 1000, 40, 1000, 80},
  {"learjet",  1, 1, 2,  950, 40,  950, 80},
  {"gulfstrm", 1, 1, 2, 1000, 40, 1000, 85},
  {"challeng", 1, 1, 2, 1000, 40, 1000, 80},
  // GA
  {"c172",     0, 0, 1, 1200, 60, 1200, 100},
  {"c208",     0, 0, 1, 1250, 60, 1200, 100},
  {"sr22",     0, 0, 1, 1150, 55, 1150, 95},
  {"da40",     0, 0, 1, 1200, 55, 1200, 100},
  {"piper",    0, 0, 1, 1200, 60, 1200, 100},
};

bool applyAircraftPreset(const char* name) {
  if (!name || !name[0]) return false;
  for (size_t i = 0; i < sizeof(ACFT_PRESETS) / sizeof(ACFT_PRESETS[0]); i++) {
    if (strcasecmp(ACFT_PRESETS[i].name, name) != 0) continue;
    if (strcasecmp(cfgAcft, ACFT_PRESETS[i].name) == 0
        && cfgSync == ACFT_PRESETS[i].sync
        && cfgAlt == ACFT_PRESETS[i].alt
        && cfgCnt == ACFT_PRESETS[i].cnt
        && cfgSc == ACFT_PRESETS[i].sc
        && cfgSp == ACFT_PRESETS[i].sp
        && cfgBc2 == ACFT_PRESETS[i].bc2
        && cfgBp == ACFT_PRESETS[i].bp) {
      return true;
    }
    cfgSync = ACFT_PRESETS[i].sync;
    cfgAlt  = ACFT_PRESETS[i].alt;
    cfgMtim = 0;
    cfgCnt  = ACFT_PRESETS[i].cnt;
    cfgSc   = ACFT_PRESETS[i].sc;
    cfgSp   = ACFT_PRESETS[i].sp;
    cfgBc2  = ACFT_PRESETS[i].bc2;
    cfgBp   = ACFT_PRESETS[i].bp;
    strncpy(cfgAcft, ACFT_PRESETS[i].name, sizeof(cfgAcft) - 1);
    cfgAcft[sizeof(cfgAcft) - 1] = 0;
    flashDirty = true;
    lastChangeMs = millis();
    Serial.printf("MSFS aircraft preset: %s\n", cfgAcft);
    return true;
  }
  return false;
}

// In MSFS Auto, the simulator owns the lights. When its packets stop (the sim
// closed, the bridge stopped or the PC went away) switch everything off rather
// than latching the last state. Manual mode and lights set while no sim was
// streaming are never touched.
constexpr uint32_t SIM_TIMEOUT_MS = 5000;
bool simStreaming = false;
uint32_t lastSimPacketMs = 0;

void simLightsTimeout() {
  if (cfgMan || !simStreaming || millis() - lastSimPacketMs < SIM_TIMEOUT_MS) return;
  simStreaming = false;
  cfgNav = cfgBcn = cfgStr = 0;
  Serial.println("MSFS data stopped - lights off");
}

void handleUdp() {
  simLightsTimeout();
  int packetSize = udp.parsePacket();
  if (packetSize <= 0 || cfgMan) return;
  simStreaming = true;
  lastSimPacketMs = millis();

  char buf[192];
  int len = udp.read(buf, sizeof(buf) - 1);
  if (len <= 0) return;
  buf[len] = '\0';
  String msg(buf);
  msg.trim();

  if (msg.indexOf("BCN=0") >= 0) cfgBcn = 0;
  if (msg.indexOf("BCN=1") >= 0) cfgBcn = 1;
  if (msg.indexOf("NAV=0") >= 0) cfgNav = 0;
  if (msg.indexOf("NAV=1") >= 0) cfgNav = 1;
  if (msg.indexOf("STR=0") >= 0) cfgStr = 0;
  if (msg.indexOf("STR=1") >= 0) cfgStr = 1;

  int ac = msg.indexOf("ACFT=");
  if (ac >= 0) {
    int start = ac + 5;
    int end = start;
    while (end < (int)msg.length()) {
      char c = msg.charAt(end);
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') break;
      end++;
    }
    String name = msg.substring(start, end);
    name.trim();
    if (name.length() > 0) applyAircraftPreset(name.c_str());
  }
}

void setup() {
  esp_brownout_disable();

  Serial.begin(115200);
  delay(1200);
  Serial.println("\n=== AircraftLights ESP32-S3 Booting ===");
  Serial.printf("Firmware: %s\n", FW_VERSION);

  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  // Hold BOOT ~2s during/just after reset to wipe Wi‑Fi and force setup hotspot
  bool forceSetup = false;
  if (digitalRead(PIN_BOOT_BTN) == LOW) {
    Serial.println("BOOT held - keep holding 2s to force Wi‑Fi setup…");
    uint32_t t0 = millis();
    while (digitalRead(PIN_BOOT_BTN) == LOW && (millis() - t0) < 2000) {
      delay(20);
    }
    if ((millis() - t0) >= 2000) {
      forceSetup = true;
      Serial.println("Forced setup portal (Wi‑Fi NVS will be cleared)");
    }
  }

  loadPrefs();
  if (forceSetup) {
    clearWifiCreds();
  }

  ledcAttach(PIN_NAV_L,    PWM_FREQ, PWM_RES);
  ledcAttach(PIN_NAV_R,    PWM_FREQ, PWM_RES);
  ledcAttach(PIN_STROBE_L, PWM_FREQ, PWM_RES);
  ledcAttach(PIN_STROBE_R, PWM_FREQ, PWM_RES);
  ledcAttach(PIN_BEACON,   PWM_FREQ, PWM_RES);

  updateLightingPattern(millis());

  server.on("/", handleRoot);
  server.on("/config", handleConfig);
  server.on("/state", handleState);
  server.on("/set", handleSet);
  server.on("/update", HTTP_GET, handleUpdateGet);
  server.on("/update", HTTP_POST, handleUpdatePost, handleUpdateUpload);
  server.on("/ghota/status", handleGhStatus);
  server.on("/ghota/prefs", handleGhPrefs);
  server.on("/ghota/auto", handleGhPrefs); // legacy alias
  server.on("/ghota/check", handleGhCheck);
  server.on("/ghota/progress", handleGhProgress);
  server.on("/wifi/status", handleWifiStatus);
  server.on("/wifi/scan", handleWifiScan);
  server.on("/wifi/connect", HTTP_POST, handleWifiConnect);
  server.on("/wifi", HTTP_POST, handleWifiSave);
  server.on("/wifi/forget", HTTP_POST, handleWifiForget);
  // Captive-portal hooks - triggers Windows “Sign in to network” / phone login sheet
  server.on("/generate_204", handleCaptivePortal);
  server.on("/gen_204", handleCaptivePortal);
  server.on("/hotspot-detect.html", handleCaptivePortal);
  server.on("/library/test/success.html", handleCaptivePortal);
  server.on("/canonical.html", handleCaptivePortal);
  server.on("/success.txt", handleCaptivePortal);
  server.on("/ncsi.txt", handleCaptivePortal);
  server.on("/connecttest.txt", handleCaptivePortal);
  server.on("/redirect", handleCaptivePortal);
  server.on("/fwlink/", handleCaptivePortal);
  server.on("/fwlink", handleCaptivePortal);
  server.on("/wpad.dat", handleWpad);
  server.onNotFound(handleCaptivePortal);

  // Bring Wi‑Fi up BEFORE udp.begin / server.begin (UDP-before-WiFi crashes ESP32-S3)
  if (wifiConfigured && !forceSetup) {
    Serial.printf("Saved Wi‑Fi found (%s) - joining router (no setup hotspot)…\n", wifiSsid);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    delay(100);
    WiFi.setSleep(false);
    WiFi.begin(wifiSsid, wifiPass);
    uint32_t startAttempt = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startAttempt < 15000) {
      delay(400);
      Serial.print('.');
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) {
      setupMode = false;
      Serial.println("========================================");
      Serial.println("Already on your home Wi‑Fi - no ESP hotspot.");
      Serial.printf("Open: http://%s/\n", WiFi.localIP().toString().c_str());
      Serial.printf("  or: http://%s.local/\n", MDNS_HOST);
      Serial.println("Hold BOOT 2s at reset to re-show setup hotspot.");
      Serial.println("========================================");
      startLanServices();
    } else {
      Serial.println("Saved Wi‑Fi failed - opening setup portal");
      startSetupPortal();
    }
  } else {
    startSetupPortal();
  }

  udp.begin(UDP_PORT);
  server.begin();
  Serial.println("HTTP server started");
}

void loop() {
  if (setupMode) {
    // Drain DNS queue quickly so OS captive probes resolve to SoftAP IP
    for (int i = 0; i < 6; i++) dnsServer.processNextRequest();
  }
  if (otaReady && !otaTaskActive) ArduinoOTA.handle();
  server.handleClient();

  if (portalTeardownAt && (int32_t)(millis() - portalTeardownAt) >= 0) {
    teardownSetupPortal();
  }

  if (otaBusy) return;
  if (!setupMode) handleUdp();
  uint32_t now = millis();
  updateLightingPattern(now);
  if (flashDirty && (now - lastChangeMs >= 800)) {
    savePrefs();
  }

  // Online GitHub traffic only when Local only is OFF and Auto-check is ON
  if (!setupMode && !cfgGhLocal && cfgGhAutoCheck && githubConfigured()
      && WiFi.status() == WL_CONNECTED) {
    if (!ghFirstCheckDone && now >= GH_FIRST_CHECK_MS) {
      ghFirstCheckDone = true;
      lastGhCheckMs = now;
      checkGithubOta(cfgGhAutoUpdate != 0);
    } else if (ghFirstCheckDone && (now - lastGhCheckMs >= GH_CHECK_INTERVAL_MS)) {
      lastGhCheckMs = now;
      checkGithubOta(cfgGhAutoUpdate != 0);
    }
  }
}