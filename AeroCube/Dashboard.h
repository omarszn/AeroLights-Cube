#pragma once
#include "DashboardAccess.h"
#include "MapTiles.h"
#include "Pages.h"
#include "ImageHeader.h"

void page(const char *body) {
  server.sendHeader("Cache-Control","no-store");
  server.sendHeader("X-Frame-Options","DENY");
  server.setContentLength(strlen(PAGE_HEAD) + strlen(body));
  server.send(200,"text/html; charset=utf-8","");
  server.sendContent_P(PAGE_HEAD);
  server.sendContent_P(body);
}
void jsonReply(const JsonDocument &d) {
  String response;
  serializeJson(d,response);
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",response);
}
void reply(const String &message = "OK") {
  JsonDocument d;
  d["message"] = message;
  jsonReply(d);
}
void reject(const String &message, int code=400) {
  server.send(code,"text/plain",message);
}
bool localPortalClient() {
  return server.client().localIP() == WiFi.softAPIP();
}
bool adminLogin() {
  return (!setupMode || localPortalClient()) &&
         server.authenticate("admin",setupMode ? portalKey().c_str() : deviceKey.c_str());
}
bool authorized() {
  if (setupMode && !localPortalClient()) {
    reject("Join the device hotspot first",403);
    return false;
  }
  const bool post = server.method() == HTTP_POST;
  if (requiresDeviceKey(server.uri().c_str(),post,setupMode) && !adminLogin()) {
    server.requestAuthentication(BASIC_AUTH,"AeroCube - admin / device or hotspot key");
    return false;
  }
  if (post && server.header("X-AeroCube") != "1") {
    reject("Use the AeroCube dashboard",403);
    return false;
  }
  return true;
}
void collectHeaders() {
  const char *keys[] = {"X-AeroCube","X-Size"};
  server.collectHeaders(keys,2);
}
void captiveRedirect() {
  server.sendHeader("Location","http://192.168.4.1/",true);
  server.send(302,"text/plain","");
}
void pairingRoutes() {
  collectHeaders();
  server.on("/",HTTP_GET,[](){ page(PAIR_PAGE); });
  server.on("/pair",HTTP_POST,[](){
    if (!authorized()) return;
    if (!touchReady || WiFi.softAPgetStationNum() != 1 || millis()-portalStarted >= PAIR_MS-30000)
      return reject("Pairing unavailable. Retry the three-start gesture.",409);
    if (pairCode.length()) return reject("A pairing request is already active. Wait 30 seconds.",409);
    char code[17];
    snprintf(code,sizeof(code),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
    pairCode = code;
    pairArmedAt = millis();
    pairHeldAt = 0;
    pairReleased = false;
    reply(pairCode);
  });
  server.onNotFound(captiveRedirect);
}
void maintenanceRoutes();
void portalRoutes() {
  collectHeaders();
  maintenanceRoutes();
  server.on("/",HTTP_GET,[]() { if (authorized()) page(PORTAL_PAGE); });
  server.on("/portal",HTTP_GET,[](){
    if (!authorized()) return;
    JsonDocument d;
    d["recovery"] = recoveryMode;
    d["paired"] = temporaryKey.length() > 0;
    d["reason"] = recoveryReason;
    jsonReply(d);
  });
  server.on("/scan",HTTP_GET,[]() {
    if (!authorized()) return;
    int count = WiFi.scanComplete();
    if (server.hasArg("again") && count != WIFI_SCAN_RUNNING) {
      WiFi.scanDelete();
      count = WiFi.scanNetworks(true);
    }
    JsonDocument d;
    d["busy"] = count == WIFI_SCAN_RUNNING;
    JsonArray list = d["networks"].to<JsonArray>();
    for (int i = 0; i < count && list.size() < 32; ++i) {
      String ssid = WiFi.SSID(i);
      if (!ssid.length()) continue;
      bool duplicate = false;
      for (JsonObjectConst item : list) if (item["ssid"] == ssid) duplicate = true;
      if (duplicate) continue;
      JsonObject item = list.add<JsonObject>();
      item["ssid"] = ssid;
      item["rssi"] = WiFi.RSSI(i);
    }
    jsonReply(d);
  });
  server.on("/join",HTTP_POST,[]() {
    if (!authorized()) return;
    if (updateBusy()) return reject("An update is running",409);
    String ssid = server.arg("ssid"), pass = server.arg("pass");
    if (!ssid.length() || ssid.length()>32 || pass.length()>63 || (pass.length() && pass.length()<8))
      return reject("Enter an SSID and either an empty or 8–63 byte password.");
    if (temporaryKey.length()) {
      String key = server.arg("key");
      if (key.length()<10 || key.length()>14 || key == temporaryKey)
        return reject("Set a new 10–14 character device key");
      for (unsigned i=0; i<key.length(); ++i)
        if (!isalnum((unsigned char)key[i])) return reject("Use letters and digits only");
      if (!prefs.putString("key",key)) return reject("Device key could not be saved",500);
    }
    if (!prefs.putString("wifi_ssid",ssid) || (pass.length() && !prefs.putString("wifi_pass",pass)))
      return reject("Wi-Fi settings could not be saved",500);
    if (!pass.length()) prefs.remove("wifi_pass");
    reply();
    rebootSoon();
  });
  server.onNotFound(captiveRedirect);
}

void sendStatus() {
  if (!authorized()) return;
  JsonDocument d;
  d["version"] = FW_VERSION;
  d["ip"] = WiFi.localIP().toString();
  d["synced"] = timeReady();
  d["app"] = activeApp;
  d["startup"] = cfg.app;
  d["brightness"] = cfg.brightness;
  d["auto"] = cfg.autoSwitch;
  d["timeout"] = cfg.timeout;
  d["lat"] = cfg.lat;
  d["lon"] = cfg.lon;
  d["radius"] = cfg.radius;
  d["navRange"] = cfg.navRange;
  d["radarColor"] = cfg.radarColor;
  d["mapDim"] = cfg.mapDim;
  d["clockTheme"] = cfg.clockTheme;
  d["map"] = mapPixels != nullptr;
  d["generation"] = mapGeneration;
  d["targets"] = radarTime && millis()-radarTime<20000 ? radar.count : -1;
  d["tz"] = cfg.tz;
  d["icao"] = cfg.icao;
  d["lights"] = cfg.lights;
  d["live"] = live();
  d["hdg"] = int(roundf(flight.heading)) % 360;
  d["gs"] = flight.speed;
  d["alt"] = flight.altitude;
  for (bool value : flight.lights) d["bits"].add(value);
  d["weather"] = weatherStatus;
  d["radar"] = radarStatus;
  d["busy"] = updateBusy();
  d["available"] = latest.url.length() > 0;
  d["installing"] = installing();
  d["progress"] = progress.load();
  d["message"] = updateMessage;
  JsonObject clean = d["cleaner"].to<JsonObject>();
  clean["active"] = cleaning();
  clean["mode"] = cleaner.mode;
  clean["brightness"] = cleaner.brightness;
  clean["remaining"] = cleaning() ? cleanerRemaining() : 0;
  jsonReply(d);
}
bool numberArg(const char *name, double lo, double hi, double &value, bool integer=false) {
  String input = server.arg(name);
  char *end;
  value = strtod(input.c_str(),&end);
  return input.length() && !*end && isfinite(value) && value>=lo && value<=hi && (!integer || value==floor(value));
}
bool editable() {
  if (!authorized()) return false;
  if (installing() || webBusy || ideBusy) { reject("Firmware installation in progress",409); return false; }
  return true;
}

// Custom basemaps arrive in small strips to keep heap use bounded during TLS.
// Never show a partial tile or a result for the previous center/radius.
void receiveMap() {
  if (!editable()) return;
  double offset;
  if (mapPixels || server.arg("generation")!=String(mapGeneration))
    return reject("Map already loaded or range changed",409);
  if (!numberArg("offset",0,Atlas::bytes-1000,offset,true)) return reject("Bad map offset");
  String hex=server.arg("pixels");
  if (hex.length()!=2000 || (offset!=0 && offset!=mapReceived)) return reject("Bad map strip",409);
  if (!customMap) customMap=static_cast<uint8_t *>(malloc(Atlas::bytes));
  if (!customMap) return reject("Not enough RAM for custom map",503);
  auto nibble=[](char c){ return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:-1; };
  for (int i=0;i<1000;i++) {
    int a=nibble(hex[2*i]),b=nibble(hex[2*i+1]);
    if (a<0 || b<0) return reject("Bad map data");
    customMap[int(offset)+i]=uint8_t((a<<4)|b);
  }
  mapReceived=size_t(offset)+1000;
  if (mapReceived==Atlas::bytes) {
    mapPixels=customMap;
    persistCustomMap(customMap);
    dirty=true;
  }
  reply();
}
void receiveNdMap() {
  if (!editable()) return;
  const bool weather = server.arg("layer") == "wx";
  if (!weather && server.arg("layer") != "map") return reject("Bad map layer");
  double offset, lat, lon, range;
  if (!numberArg("offset",0,ndMapBytes-1000,offset,true)) return reject("Bad map offset");
  String hex=server.arg("pixels");
  if (hex.length()!=2000) return reject("Bad map data");
  uint8_t *&build = weather ? ndWxBuild : ndMapBuild;
  size_t &got = weather ? ndWxGot : ndMapGot;
  if (offset == 0) {
    if (!numberArg("lat",-85,85,lat) || !numberArg("lon",-180,180,lon) ||
        !numberArg("range",1,320,range,true)) return reject("Bad map area");
    if (!build) build = static_cast<uint8_t *>(malloc(ndMapBytes));
    if (!build) return reject("Not enough RAM for airport map",503);
    got = 0;
    ndMapLat = float(lat);
    ndMapLon = float(lon);
    ndMapRange = int(range);
    if (weather) ndWxReady = false;
    else ndMapReady = false;
  } else if (offset != got || !build) return reject("Bad map strip",409);
  auto nibble=[](char c){ return c>='0' && c<='9'?c-'0':c>='a' && c<='f'?c-'a'+10:-1; };
  for (int i=0;i<1000;i++) {
    int a=nibble(hex[2*i]),b=nibble(hex[2*i+1]);
    if (a<0 || b<0) return reject("Bad map data");
    build[int(offset)+i]=uint8_t((a<<4)|b);
  }
  got = size_t(offset)+1000;
  if (got == ndMapBytes) {
    uint8_t *&shown = weather ? ndWx : ndMap;
    if (!shown) shown = static_cast<uint8_t *>(malloc(ndMapBytes));
    if (!shown) return reject("Not enough RAM for airport map",503);
    memcpy(shown, build, ndMapBytes);
    if (weather) ndWxReady = true;
    else ndMapReady = true;
    dirty = true;
  }
  reply();
}
void saveControls() {
  if (!editable()) return;
  double value;
  if (numberArg("app",1,3,value,true)) chooseApp(value);
  else if (server.arg("zoom")=="in" || server.arg("zoom")=="out") {
    setRange(zoomRange(server.arg("zoom")=="in"));
  } else if (server.arg("navZoom")=="in" || server.arg("navZoom")=="out") {
    setNavRange(NavScale::step(cfg.navRange,server.arg("navZoom")=="in"));
  } else if (numberArg("radarColor",0,3,value,true)) {
    cfg.radarColor = uint8_t(value);
    prefs.putUChar("radarColor",cfg.radarColor);
    dirty = true;
  } else if (numberArg("clockTheme",0,2,value,true)) {
    cfg.clockTheme = uint8_t(value);
    prefs.putUChar("clockTheme",cfg.clockTheme);
    dirty = true;
  } else if (numberArg("mapDim",0,1,value,true)) {
    cfg.mapDim = value == 1;
    prefs.putBool("mapDim",cfg.mapDim);
    dirty = true;
  } else if (numberArg("sensitivity",0,2,value,true)) {
    cfg.sensitivity = uint8_t(value);
    prefs.putUChar("sensitivity",cfg.sensitivity);
  } else if (numberArg("brightness",1,100,value,true)) {
    cfg.brightness = value;
    if (!cleaning()) setBacklight(cfg.brightness);  // otherwise applied when cleaning ends
    prefs.putUChar("brightness",cfg.brightness);
  } else return reject("Invalid control");
  reply();
}
// Changes the admin password (the device key) for good: it is written to NVS,
// verified by reading it back, and applied to the live web login and the
// Arduino IDE uploader. Only on the home network, and only with the old key.
void changePassword() {
  if (!editable()) return;
  if (setupMode) return reject("Join your home Wi-Fi network to change the password",409);
  const String current = server.arg("current"), next = server.arg("next");
  if (current != deviceKey) return reject("Current password is incorrect",403);
  if (!validDeviceKey(next.c_str())) return reject("Use 8–20 letters and digits");
  if (next == deviceKey) return reject("Choose a different password");
  if (!prefs.putString("key",next) || prefs.getString("key","") != next) {
    prefs.putString("key",deviceKey);
    return reject("Password could not be saved",500);
  }
  deviceKey = next;
  ArduinoOTA.setPassword(deviceKey.c_str());
  reply("Password changed. Sign in again with the new password.");
}
void startCleaning() {
  if (!editable()) return;
  if (!displayReady) return reject("Display unavailable",503);
  double mode, minutes, level;
  if (!numberArg("mode",0,1,mode,true) || !numberArg("minutes",0,30,minutes,true) ||
      !numberArg("brightness",10,100,level,true) || !CleanerPlan::valid(mode,minutes,level))
    return reject("Choose a mode, 15 min, 30 min or continuous, and 10–100% brightness");
  startCleaner(mode,minutes,level);
  reply(minutes ? "Screen cleaner running" : "Screen cleaner running until stopped");
}
void stopCleaning() {
  if (!authorized()) return;
  stopCleaner();
  reply("Screen cleaner stopped");
}
void saveSettings() {
  if (!editable()) return;
  double lat, lon, radius, tz, timeout, automatic;
  if (!numberArg("lat",-90,90,lat) || !numberArg("lon",-180,180,lon) ||
      !numberArg("radius",1,250,radius,true) || !numberArg("tz",-12,14,tz) ||
      tz*4 != round(tz*4) || !numberArg("timeout",0,86400,timeout,true) ||
      !numberArg("auto",0,1,automatic,true)) return reject("Invalid location, offset or timeout");
  String icao = server.arg("icao"), host = server.arg("lights");
  icao.trim(); icao.toUpperCase(); host.trim();
  if (icao.length() && icao.length()!=4) return reject("Enter four ICAO characters or leave blank");
  for (unsigned i=0; i<icao.length(); ++i) if (!isalnum((unsigned char)icao[i])) return reject("Invalid ICAO");
  if (host.length()>=sizeof(cfg.lights)) return reject("Host too long");
  for (unsigned i=0; i<host.length(); ++i)
    if (!isalnum((unsigned char)host[i]) && host[i]!='.' && host[i]!='-') return reject("Enter hostname or IPv4 only");
  bool moved = cfg.lat != float(lat) || cfg.lon != float(lon);
  bool newMap = moved || cfg.radius != radius;
  if (moved || icao != cfg.icao) {
    weatherTime = nextWeather = 0;
    weatherStatus = "Idle";
  }
  cfg.lat = lat; cfg.lon = lon; cfg.radius = radius; cfg.tz = tz;
  if (newMap) resetRadar();
  cfg.timeout = timeout; cfg.autoSwitch = automatic;
  icao.toCharArray(cfg.icao,sizeof(cfg.icao));
  host.toCharArray(cfg.lights,sizeof(cfg.lights));
  prefs.putFloat("lat",cfg.lat);
  prefs.putFloat("lon",cfg.lon);
  prefs.putInt("radius",cfg.radius);
  prefs.putFloat("tz",cfg.tz);
  prefs.putUInt("timeout",cfg.timeout);
  prefs.putBool("auto",cfg.autoSwitch);
  prefs.putString("icao",cfg.icao);
  prefs.putString("lights",cfg.lights);
  dirty = true;
  reply();
}

void queueUpdate(Job job) {
  if (!authorized()) return;
  if (updateBusy()) return reject("Update already in progress",409);
  if (!worker || !timeReady()) return reject("HTTPS needs a running worker and NTP sync",503);
  if (job == INSTALL && !latest.url.length()) return reject("Check for a newer release first");
  if (job == CHECK) latest = Release{};
  pending = job;
  progress.store(0);
  updateMessage = job == CHECK ? "Checking GitHub..." : "Installing " + latest.tag;
  reply(updateMessage);
}

String uploadError;
size_t expectedBytes;
void stopUpload(const String &error) {
  if (webBusy && Update.isRunning()) Update.abort();
  webBusy = false;
  uploadError = error;
  if (setupMode && displayReady) showNetwork(AP_NAME,WiFi.softAPIP().toString(),true);
  dirty = true;
}
const esp_partition_t *uploadSlot() {
  const auto *slot = esp_ota_get_next_update_partition(nullptr);
  const auto *running = esp_ota_get_running_partition();
  return running && slot && slot->address != running->address ? slot : nullptr;
}
void uploadChunk() {
  HTTPUpload &u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    if (webBusy) return stopUpload("Select a single application image");
    if (!adminLogin() || server.header("X-AeroCube")!="1") return;
    if (updateBusy() || rebooting) { uploadError = "Updater busy"; return; }
    uploadError = "";
    long bytes = server.header("X-Size").toInt();
    const auto *slot = uploadSlot();
    if (u.name!="firmware" || (u.filename!=AeroOTA::ASSET && u.filename!="AeroCube.ino.bin") ||
        bytes < 1024 || !slot || size_t(bytes)>slot->size) {
      uploadError = "Select AeroCube-ESP32.bin or AeroCube.ino.bin that fits the OTA slot";
      return;
    }
    expectedBytes = bytes;
    webBusy = true;
  } else if (webBusy && u.status == UPLOAD_FILE_WRITE) {
    if (!u.totalSize) {
      // Reject foreign chips and bootloaders before erasing the inactive slot.
      if (!cubeImageHeader(u.buf,u.currentSize))
        return stopUpload("Not a classic ESP32 application image");
      if (!Update.begin(expectedBytes,U_FLASH)) return stopUpload(Update.errorString());
      showUpdate("Local OTA",0);
    }
    if (u.totalSize+u.currentSize>expectedBytes) return stopUpload("Upload exceeds declared size");
    if (Update.write(u.buf,u.currentSize) != u.currentSize) return stopUpload(Update.errorString());
    int percent = (u.totalSize + u.currentSize) * 100 / expectedBytes;
    if (percent / 5 != int(u.totalSize * 100 / expectedBytes) / 5) showUpdate("Local OTA",percent);
  } else if (webBusy && u.status == UPLOAD_FILE_ABORTED) {
    stopUpload("Upload interrupted");
  }
}
void finishUpload() {
  if (!authorized()) return;
  if (!webBusy) return reject(uploadError.length() ? uploadError : String("No firmware uploaded"));
  HTTPUpload &u = server.upload();
  if (uploadError.length() || u.status != UPLOAD_FILE_END || u.totalSize != expectedBytes) {
    stopUpload("Incomplete firmware upload");
    return reject(uploadError);
  }
  if (!Update.end()) {
    stopUpload(Update.errorString());
    return reject(uploadError);
  }
  webBusy = false;
  server.send(200,"text/plain","Installed. Rebooting...");
  rebootSoon();
}

const char *resetName() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "Power on";
    case ESP_RST_SW: return "Software restart";
    case ESP_RST_PANIC: return "Panic";
    case ESP_RST_INT_WDT: return "Interrupt watchdog";
    case ESP_RST_TASK_WDT: return "Task watchdog";
    case ESP_RST_WDT: return "Watchdog";
    case ESP_RST_BROWNOUT: return "Brownout";
    default: return "Other";
  }
}
void sendDiagnostics() {
  if (!authorized()) return;
  JsonDocument d;
  if (touchReady) {
    d["pin"] = TOUCH_PIN;
    d["baseline"] = int(button.idle);
    d["touch"] = setupMode ? touchRead(TOUCH_PIN) : button.raw;
    if (!setupMode) {
      d["threshold"] = int(button.idle-button.drop(cfg.sensitivity));
      d["sensitivity"] = cfg.sensitivity;
      d["low"] = button.recentLow;
      d["pressed"] = button.pressed;
      d["taps"] = button.taps;
      d["holds"] = button.holds;
    }
  }
  if (server.hasArg("pad")) return jsonReply(d);
  const auto *running = esp_ota_get_running_partition();
  const auto *slot = uploadSlot();
  d["version"] = FW_VERSION;
  d["mode"] = recoveryMode ? RECOVERY_AP : setupMode ? AP_NAME : "Local network";
  d["ip"] = (setupMode ? WiFi.softAPIP() : WiFi.localIP()).toString();
  d["recovery"] = recoveryMode;
  d["reason"] = recoveryReason;
  d["busy"] = updateBusy();
  d["running"] = running ? running->label : "Unknown";
  d["target"] = slot ? slot->label : "None";
  d["capacity"] = slot ? slot->size : 0;
  d["chip"] = ESP.getChipModel();
  d["revision"] = ESP.getChipRevision();
  d["flash"] = ESP.getFlashChipSize();
  d["depth"] = displayReady ? frame.getColorDepth() : 0;
  d["heap"] = ESP.getFreeHeap();
  d["largest"] = ESP.getMaxAllocHeap();
  d["psram"] = ESP.getPsramSize();
  d["freePsram"] = ESP.getFreePsram();
  d["uptime"] = millis()/1000;
  d["reset"] = resetName();
  d["crashes"] = bootRecord.crashes;
  d["display"] = recoveryMode ? "Skipped" : displayReady ? "Framebuffer allocated" : "Allocation failed";
  d["boot"] = recoveryMode ? "Recovery" : bootRecord.unproven ? "Observing startup" : "Stable";
  JsonArray partitions = d["partitions"].to<JsonArray>();
  for (auto it = esp_partition_find(ESP_PARTITION_TYPE_ANY,ESP_PARTITION_SUBTYPE_ANY,nullptr);
       it; it = esp_partition_next(it)) {
    const auto *p = esp_partition_get(it);
    JsonObject item = partitions.add<JsonObject>();
    item["label"] = p->label;
    item["address"] = p->address;
    item["size"] = p->size;
  }
  jsonReply(d);
}
bool maintenanceAllowed() {
  if (!authorized()) return false;
  if (!updateBusy() && !rebooting) return true;
  reject("Updater busy",409);
  return false;
}
void maintenanceRoutes() {
  server.on("/update",HTTP_GET,[](){ if (authorized()) page(UPLOAD_PAGE); });
  server.on("/update",HTTP_POST,finishUpload,uploadChunk);
  server.on("/diagnostics",HTTP_GET,[](){ if (authorized()) page(DIAGNOSTICS_PAGE); });
  server.on("/api/diagnostics",HTTP_GET,sendDiagnostics);
  // Reading the full inactive image is expensive. Do it only on explicit request.
  server.on("/fallback",HTTP_GET,[](){
    if (!maintenanceAllowed()) return;
    String sha;
    const auto *p = previousImage(false,sha);
    if (!p) return reject("No eligible alternate application found.",409);
    JsonDocument d;
    d["slot"] = p->label;
    d["sha"] = sha;
    jsonReply(d);
  });
  server.on("/rollback",HTTP_POST,[](){
    if (!maintenanceAllowed()) return;
    if (!selectPrevious(false,server.arg("sha")))
      return reject("Cannot select this image. Check the other slot again.",409);
    reply("Other slot selected. Rebooting…");
    rebootSoon();
  });
  server.on("/recovery",HTTP_POST,[](){
    if (!maintenanceAllowed()) return;
    if (!recoveryMode && !prefs.putBool("rescue",true)) return reject("Could not schedule recovery",500);
    reply(recoveryMode ? "Restarting with saved settings…" : "Join AeroCube-Recovery with your device key. Open http://192.168.4.1/");
    rebootSoon();
  });
}
void dashboardRoutes() {
  collectHeaders();
  maintenanceRoutes();
  server.on("/",HTTP_GET,[](){ if (authorized()) page(DASHBOARD_PAGE); });
  server.on("/status",HTTP_GET,sendStatus);
  server.on("/map.js",HTTP_GET,[](){
    if (!authorized()) return;
    server.sendHeader("Cache-Control","no-cache");
    server.send_P(200,"text/javascript",MAP_SCRIPT);
  });
  server.on("/map",HTTP_POST,receiveMap);
  server.on("/ndmap",HTTP_POST,receiveNdMap);
  server.on("/control",HTTP_POST,saveControls);
  server.on("/settings",HTTP_POST,saveSettings);
  server.on("/password",HTTP_POST,changePassword);
  server.on("/cleaner/start",HTTP_POST,startCleaning);
  server.on("/cleaner/stop",HTTP_POST,stopCleaning);
  server.on("/reset",HTTP_POST,[](){
    if (!editable()) return;
    prefs.remove("wifi_ssid");
    prefs.remove("wifi_pass");
    reply("Wi-Fi forgotten. Rebooting into AeroCube-Setup...");
    rebootSoon();
  });
  server.on("/check",HTTP_POST,[](){ queueUpdate(CHECK); });
  server.on("/install",HTTP_POST,[](){ queueUpdate(INSTALL); });
}
