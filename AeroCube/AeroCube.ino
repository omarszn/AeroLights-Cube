// AeroLights-Cube | GeekMagic SmallTV Pro | classic ESP32, Arduino-ESP32 3.3.12
// TFT_eSPI compiles separately. Edit these SPI definitions in build_opt.h beside
// this sketch so BOTH the sketch and the library see the same wiring:
// TFT_MOSI=23, TFT_SCLK=18, TFT_CS=-1 (5 on some boards), TFT_DC=2, TFT_RST=4.
#define BACKLIGHT_PIN 25
#define BACKLIGHT_ACTIVE_LOW true
#define TOUCH_PIN 32
#define TOUCH_RATIO 0.82f   // Deliberately stricter physical confirmation in recovery only
#define PANEL_ROTATION 0
#include <AeroLightsOTA.h>

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ArduinoOTA.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiUdp.h>
#include <atomic>
#include <time.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include "NavScale.h"
#include "TouchInput.h"

#if !defined(CONFIG_IDF_TARGET_ESP32) || !defined(ST7789_DRIVER) || TFT_WIDTH != 240 || TFT_HEIGHT != 240
#error "Select ESP32 Dev Module and keep build_opt.h beside AeroCube.ino"
#endif

constexpr char HOST[] = "aerocube";
constexpr char AP_NAME[] = "AeroCube-Setup";
constexpr uint16_t UDP_PORT = 4211;
constexpr uint32_t LIVE_MS = 2000;
enum App : uint8_t { ND = 1, RADAR, CLOCK_APP };
struct Settings {
  uint8_t app = CLOCK_APP, brightness = 75;
  uint8_t sensitivity = 1;
  uint8_t radarColor = 0;
  uint8_t clockTheme = 0;
  bool mapDim = false;
  int navRange = NavScale::defaultNm;
  bool autoSwitch = true;
  uint32_t timeout = 30;
  float lat = 25.36915f, lon = 55.49644f, tz = 4;
  int radius = 40;
  char icao[5] = "OMSJ";
  char lights[65] = "aircraftlights.local";
} cfg;

struct Flight {
  float heading, selected, track, distance;
  int speed, altitude;
  char waypoint[11];
  bool lights[4];
  int8_t fuel = -1;          // percent of tank capacity, -1 when unknown
  int8_t power = -1;         // N1 or throttle % to set, -1 unknown
  bool n1 = false;           // power is jet N1, otherwise throttle percent
  int16_t rangeNm = -1;      // NM still flyable at the current burn
  int16_t leftNm = -1;       // NM remaining to the destination
  bool fuelShort = false;    // range cannot cover leftNm even at low power
  bool manual = false;       // direct-to or a waypoint that was not on the plan
  // Flight plan from the active leg's origin onwards, heading-up, tenths of a NM.
  static constexpr int maxRoute = 16;
  uint8_t routeCount = 0;
  int16_t routeX[maxRoute], routeY[maxRoute];
  char routeName[maxRoute][7];
} flight{};
constexpr const char *LIGHT_KEYS[] = {"nav", "beacon", "strobe", "taxi"};
struct Target {
  float x, y, course;
  int altitude;
  char id[9];
};
struct Scope {
  Target aircraft[48];
  int count = 0;
} radar;
struct Weather {
  float temp, humidity, pressure;
  int wind, direction;
  int oktas = -1;
} weather{};

Preferences prefs;
WebServer server(80);
DNSServer dns;
WiFiUDP udp;
TFT_eSPI tft;
TFT_eSprite frame(&tft);
String deviceKey, updateMessage = "Ready";
uint8_t activeApp;
bool setupMode = false, ideBusy = false, webBusy = false, rebooting = false;
bool received = false, autoEntered = false, dirty = true;
uint32_t routeFlashUntil = 0;
uint32_t lastPacket, radarTime, weatherTime, onlineAt, restartAt;
float baseline;
TouchInput button;
struct PadSample { uint32_t value, at; };
QueueHandle_t padSamples = nullptr;
// The render task and web previews share one sprite. Whoever holds the lock
// owns the sprite and the SPI bus for a complete frame.
SemaphoreHandle_t frameLock = nullptr;
struct FrameGuard {
  FrameGuard() { if (frameLock) xSemaphoreTake(frameLock,portMAX_DELAY); }
  ~FrameGuard() { if (frameLock) xSemaphoreGive(frameLock); }
};
#include "Canvas.h"
#include "RadarMap.h"

uint32_t nextRadar;
String radarStatus = "Idle";
void resetRadar() {
  radarTime = nextRadar = 0;
  radarStatus = "Idle";
  selectMap();
  dirty = true;
}
void setRange(int nm) {
  if (cfg.radius == nm) return;
  cfg.radius = nm;
  prefs.putInt("radius",nm);
  resetRadar();
}
void setNavRange(int nm) {
  if (cfg.navRange == nm || !NavScale::valid(nm)) return;
  cfg.navRange = nm;
  prefs.putInt("navRange",nm);
  dirty = true;
}

bool live() { return received && millis() - lastPacket < LIVE_MS; }
int wifiDbm() { return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0; }
uint32_t heapFree() { return ESP.getFreeHeap(); }
bool timeReady() { return time(nullptr) > 1700000000; }
bool due(uint32_t deadline) { return int32_t(millis() - deadline) >= 0; }
void rebootSoon() {
  rebooting = true;
  restartAt = millis() + 1500;
}

// A manual choice is the boot default. Automatic transitions never write NVS.
void chooseApp(uint8_t app) {
  activeApp = cfg.app = app;
  autoEntered = false;
  prefs.putUChar("app", app);
  dirty = true;
}

void setBacklight(int percent) {
  int duty = (percent * 255 + 50) / 100;
  ledcWrite(BACKLIGHT_PIN, BACKLIGHT_ACTIVE_LOW ? 255 - duty : duty);
}
#include "ScreenCleaner.h"

void loadSettings() {
  prefs.begin("aerocube", false);
  deviceKey = prefs.getString("key", "");
  if (!deviceKey.length()) {
    deviceKey = String(10000000UL + esp_random() % 90000000UL);
    prefs.putString("key", deviceKey);
  }
  activeApp = cfg.app = prefs.getUChar("app", cfg.app);
  cfg.brightness = prefs.getUChar("brightness", cfg.brightness);
  cfg.sensitivity = prefs.getUChar("sensitivity",1);
  if (cfg.sensitivity>2) cfg.sensitivity=1;
  cfg.radarColor = prefs.getUChar("radarColor",0);
  if (cfg.radarColor>3) cfg.radarColor=0;
  cfg.mapDim = prefs.getBool("mapDim",false);
  cfg.clockTheme = prefs.getUChar("clockTheme",0);
  if (cfg.clockTheme>2) cfg.clockTheme=0;
  int range=prefs.getInt("navRange",NavScale::defaultNm);
  if (NavScale::valid(range)) cfg.navRange=range;
  cfg.autoSwitch = prefs.getBool("auto", cfg.autoSwitch);
  cfg.timeout = prefs.getUInt("timeout", cfg.timeout);
  cfg.lat = prefs.getFloat("lat", cfg.lat);
  cfg.lon = prefs.getFloat("lon", cfg.lon);
  cfg.radius = prefs.getInt("radius", cfg.radius);
  selectMap();
  cfg.tz = prefs.getFloat("tz", cfg.tz);
  prefs.getString("icao", cfg.icao).toCharArray(cfg.icao, sizeof(cfg.icao));
  prefs.getString("lights", cfg.lights).toCharArray(cfg.lights, sizeof(cfg.lights));
}

// Sample independently of slow framebuffer transfers. Only loop() consumes
// gestures and changes the display, network queries or preferences.
void readPadTask(void *) {
  for (;;) {
    PadSample sample{touchRead(TOUCH_PIN),millis()};
    xQueueSend(padSamples,&sample,0);
    delay(10);
  }
}

void processTouch(uint32_t value, uint32_t now) {
  static uint8_t pressedApp;
  // Median of three rejects the single-sample dips Wi-Fi bursts cause on T9.
  static uint32_t recent[3];
  if (value) {
    recent[0]=recent[1]; recent[1]=recent[2]; recent[2]=value;
    if (recent[0]) {
      const uint32_t a=recent[0], b=recent[1], c=recent[2];
      value = max(min(a,b),min(max(a,b),c));
    }
  }
  bool wasPressed=button.pressed;
  auto event=button.sample(value,now,cfg.sensitivity);
  if (!wasPressed && button.pressed) pressedApp=activeApp;
  if (cleaning()) {
    // Any deliberate touch ends cleaning; it never zooms or switches apps.
    if (event!=TouchInput::None) stopCleaner();
    return;
  }
  if (event==TouchInput::Hold) chooseApp(activeApp%3+1);
  else if (event==TouchInput::Tap && pressedApp==activeApp) {
    if (activeApp==RADAR) setRange(cfg.radius==1 ? 250 : zoomRange(true));
    else if (activeApp==ND) setNavRange(NavScale::step(cfg.navRange,true,true));
  }
  if (wasPressed!=button.pressed) dirty=true;
}

void handleTouch() {
  if (padSamples) {
    PadSample sample;
    while (xQueueReceive(padSamples,&sample,0)==pdTRUE) {
      if (millis()-sample.at < 400) processTouch(sample.value,sample.at);
    }
  } else {
    static uint32_t sampled;
    if (millis()-sampled<10) return;
    sampled=millis();
    processTouch(touchRead(TOUCH_PIN),sampled);
  }
  if (button.pressed && millis()-button.downAt<TouchInput::holdMs) {
    // Make progress visible even on the slower clock screen.
    static uint32_t lastFeedback;
    if (millis()-lastFeedback<50) return;
    lastFeedback=millis();
    dirty = true;
  }
}

bool validNumber(JsonVariantConst v, float lo, float hi) {
  return v.is<float>() && v.as<float>() >= lo && v.as<float>() <= hi;
}

void receiveFlight() {
  // Bound work per loop even if the LAN is busy. Only complete samples count.
  for (int n = 0; n < 6; ++n) {
    int size = udp.parsePacket();
    if (size <= 0) break;
    char packet[512];
    if (size >= int(sizeof(packet))) { udp.clear(); continue; }
    if (udp.read(packet, size) != size) continue;
    JsonDocument d;
    if (deserializeJson(d, packet, size, DeserializationOption::NestingLimit(2)) ||
        !validNumber(d["hdg"], 0, 360) || !validNumber(d["sel"], 0, 360) ||
        !validNumber(d["dtk"], 0, 360) || !validNumber(d["dist"], 0, 30000) ||
        !validNumber(d["gs"], 0, 5000) || !validNumber(d["alt"], -5000, 150000) ||
        !d["wpt"].is<const char *>()) continue;
    Flight next{};
    bool ok = true;
    for (int i = 0; i < 4; ++i) {
      JsonVariantConst bit = d[LIGHT_KEYS[i]];
      if (!bit.is<int>() || (bit != 0 && bit != 1)) ok = false;
      next.lights[i] = bit.as<int>() == 1;
    }
    if (!ok) continue;
    next.heading = d["hdg"];
    next.selected = d["sel"];
    next.track = d["dtk"];
    next.distance = d["dist"];
    next.speed = d["gs"];
    next.altitude = d["alt"];
    strlcpy(next.waypoint, d["wpt"].as<const char *>(), sizeof(next.waypoint));
    // MSFS names its own ATC-plan leg "ATC.". That is not the next fix.
    if (!strcmp(next.waypoint, "ATC") || !strcmp(next.waypoint, "ATC."))
      next.waypoint[0] = 0;
    if (validNumber(d["fuel"], 0, 100)) next.fuel = d["fuel"].as<int>();
    if (validNumber(d["pwr"], 0, 100)) next.power = d["pwr"].as<int>();
    next.n1 = d["n1"] == 1;
    if (validNumber(d["rng"], 0, 30000)) next.rangeNm = d["rng"].as<int>();
    if (validNumber(d["left"], 0, 30000)) next.leftNm = d["left"].as<int>();
    next.fuelShort = d["low"] == 1;
    next.manual = d["man"] == 1;
    // Optional route: x,y pairs plus one space-separated name per point.
    JsonArrayConst rt = d["rt"];
    const char *names = d["rn"] | "";
    if (rt.size() >= 4 && rt.size() % 2 == 0 && rt.size() <= 2 * Flight::maxRoute) {
      for (size_t i = 0; i < rt.size(); i += 2) {
        if (!validNumber(rt[i], -32000, 32000) || !validNumber(rt[i+1], -32000, 32000)) break;
        const int n = next.routeCount++;
        next.routeX[n] = rt[i].as<int>();
        next.routeY[n] = rt[i+1].as<int>();
        while (*names == ' ') ++names;
        size_t len = strcspn(names, " ");
        strlcpy(next.routeName[n], names, min(len + 1, sizeof(next.routeName[n])));
        names += len;
      }
      if (next.routeCount < 2) next.routeCount = 0;
    }
    if (!live() && cfg.autoSwitch && activeApp == CLOCK_APP) {
      activeApp = ND;
      autoEntered = dirty = true;
    }
    // Passing a waypoint, or taking a manual one, flashes the navigation screen.
    if (flight.waypoint[0] && strcmp(flight.waypoint, next.waypoint) != 0)
      routeFlashUntil = millis() + 5000;
    else if (next.manual && !flight.manual)
      routeFlashUntil = millis() + 5000;
    flight = next;
    received = true;
    lastPacket = millis();
  }
  if (autoEntered && cfg.timeout && millis() - lastPacket >= cfg.timeout * 1000UL) {
    activeApp = CLOCK_APP;
    autoEntered = false;
    dirty = true;
  }
}

#include "Recovery.h"
#include "Display.h"
#include "Online.h"
#include "Dashboard.h"

bool displayPaused() {
  return !displayReady || setupMode || ideBusy || webBusy || rebooting || installing() ||
         millis()-onlineAt < 6500;
}
// Runs above the loop's priority on the same core, so it must always sleep
// between frames: a frame that overruns its period would otherwise starve the
// web server, touch, UDP and HTTPS job handling in loop().
constexpr uint32_t RENDER_IDLE_MS = 15;
void renderTask(void *) {
  for (;;) {
    const uint32_t started = millis();
    if (!displayPaused()) {
      FrameGuard guard;
      if (!displayPaused()) drawApp();
    }
    const uint32_t period = cleaning() ? 200 : activeApp==RADAR ? 50 : activeApp==ND ? 50 : 100;
    const uint32_t spent = millis()-started;
    delay(spent+RENDER_IDLE_MS < period ? period-spent : RENDER_IDLE_MS);
  }
}
void startRenderer() {
  frameLock = xSemaphoreCreateMutex();
  if (!frameLock || xTaskCreatePinnedToCore(renderTask,"AeroRender",6144,nullptr,2,nullptr,1) != pdPASS) {
    if (frameLock) vSemaphoreDelete(frameLock);
    frameLock = nullptr;
  }
}

void startPortal() {
  setupMode = true;
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  WiFi.mode(pairingMode ? WIFI_AP : WIFI_AP_STA);
  IPAddress address(192, 168, 4, 1);
  WiFi.softAPConfig(address, address, IPAddress(255,255,255,0));
  const char *name = recoveryMode ? RECOVERY_AP : AP_NAME;
  bool started = pairingMode ? WiFi.softAP(PAIR_AP,nullptr,1,0,1)
                             : WiFi.softAP(name,portalKey().c_str(),1,0,1);
  if (!started) { delay(1500); ESP.restart(); return; }
  portalStarted = millis();
  dns.start(53, "*", address);
  if (pairingMode) pairingRoutes();
  else {
    portalRoutes();
    WiFi.scanNetworks(true);
  }
  server.begin();
}

void startStation() {
  configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  ArduinoOTA.setHostname(HOST);
  ArduinoOTA.setPassword(deviceKey.c_str());
  ArduinoOTA.onStart([]() {
    ideBusy = true;
    showMessage("Arduino OTA", "DO NOT POWER OFF");
  });
  ArduinoOTA.onError([](ota_error_t) {
    ideBusy = false;
    dirty = true;
    updateMessage = "Arduino OTA failed";
  });
  ArduinoOTA.onEnd([]() { rebootSoon(); });
  ArduinoOTA.begin();  // also calls MDNS.begin(HOST) and advertises _arduino
  MDNS.addService("http", "tcp", 80);
  udp.begin(UDP_PORT);
  dashboardRoutes();
  server.begin();
}

void initTouch() {
  touchRead(TOUCH_PIN); // initialize the driver before collecting a baseline
  delay(80);
  uint32_t sum=0,valid=0;
  for (int i = 0; i < 32; ++i) {
    uint32_t reading=touchRead(TOUCH_PIN);
    if (reading) { sum+=reading; ++valid; }
    delay(10);
  }
  baseline=valid ? float(sum)/valid : 0;
  button.idle=baseline;
  touchReady = baseline > 0;
  if (!setupMode && touchReady) {
    padSamples=xQueueCreate(32,sizeof(PadSample));
    if (padSamples && xTaskCreate(readPadTask,"AeroTouch",3072,nullptr,2,nullptr)!=pdPASS) {
      vQueueDelete(padSamples);
      padSamples=nullptr; // keep polling in loop if the extra task cannot fit
    }
  }
}

void initDisplay() {
  ledcAttach(BACKLIGHT_PIN, 5000, 8);
  setBacklight(0);
  tft.init();
  tft.setRotation(PANEL_ROTATION);
  frame.setColorDepth(16);
  displayReady = frame.createSprite(240, BAND_ROWS) != nullptr;
  if (!displayReady) return; // keep serving recovery and diagnostics without SPI
  showNetwork(setupMode ? AP_NAME : "aerocube.local",
              (setupMode ? WiFi.softAPIP() : WiFi.localIP()).toString(),setupMode);
  setBacklight(cfg.brightness);
}

void setup() {
  Serial.begin(115200);
  WiFi.persistent(false);
  WiFi.setHostname(HOST);
  WiFi.mode(WIFI_STA);
  loadSettings();
  beginRecovery();
  if (pairingMode || recoveryMode) {
    startPortal();
    if (pairingMode) initTouch();
    return;
  }
  String ssid = prefs.getString("wifi_ssid", "");
  if (ssid.length()) {
    String password = prefs.getString("wifi_pass", "");
    if (!password.length()) WiFi.setMinSecurity(WIFI_AUTH_OPEN);
    WiFi.begin(ssid.c_str(), password.length() ? password.c_str() : nullptr);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
      serviceBootGuard();
      delay(50);
    }
  }
  if (ssid.length() && WiFi.status() == WL_CONNECTED) startStation();
  else startPortal();
  initDisplay();
  initTouch();
  onlineAt = millis();
  if (!setupMode) {
    startWorker();
    if (displayReady) startRenderer();
  }
}

void loop() {
  delay(1);
  if (rebooting) {
    if (due(restartAt)) ESP.restart();
    return;
  }
  if (!recoveryMode && !pairingMode) serviceBootGuard();
  if (setupMode) dns.processNextRequest();
  server.handleClient();
  if (pairingMode && !rebooting) servicePairing();
  if (recoveryMode && !webBusy && !rebooting && millis()-portalStarted >= RESCUE_MS) rebootSoon();
  if (setupMode || rebooting) return;
  if (!updateBusy()) ArduinoOTA.handle();
  if (ideBusy || webBusy || rebooting) return;
  serviceCleaner();
  serviceWorker();
  if (rebooting || installing()) return;
  if (touchReady) handleTouch();
  else {
    static uint32_t retried;
    if (millis()-retried>=2000) {
      retried=millis();
      button.idle=touchRead(TOUCH_PIN);
      touchReady=button.idle>0;
    }
  }
  receiveFlight();
  if (frameLock || displayPaused()) return;
  // Fallback if the render task could not be created.
  static uint32_t painted;
  if (dirty || millis() - painted >= 100U) {
    painted = millis();
    drawApp();
    dirty = false;
  }
}
