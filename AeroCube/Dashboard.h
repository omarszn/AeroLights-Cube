#pragma once
#include "Pages.h"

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
bool authorized() {
  if (!setupMode && !server.authenticate("admin", deviceKey.c_str())) {
    server.requestAuthentication(BASIC_AUTH,"AeroCube - key on startup display");
    return false;
  }
  if (server.method() == HTTP_POST && server.header("X-AeroCube") != "1") {
    reject("Use the AeroCube dashboard",403);
    return false;
  }
  return true;
}
void collectHeaders() {
  const char *keys[] = {"X-AeroCube","X-Size"};
  server.collectHeaders(keys,2);
}
void portalRoutes() {
  collectHeaders();
  server.on("/",HTTP_GET,[]() { page(PORTAL_PAGE); });
  server.on("/scan",HTTP_GET,[]() {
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
    String ssid = server.arg("ssid"), pass = server.arg("pass");
    if (!ssid.length() || ssid.length()>32 || pass.length()>63 || (pass.length() && pass.length()<8))
      return reject("Enter an SSID and either an empty or 8–63 byte password.");
    if (!prefs.putString("wifi_ssid",ssid) || (pass.length() && !prefs.putString("wifi_pass",pass)))
      return reject("Wi-Fi settings could not be saved",500);
    if (!pass.length()) prefs.remove("wifi_pass");
    reply();
    rebootSoon();
  });
  server.onNotFound([]() {
    server.sendHeader("Location","http://192.168.4.1/",true);
    server.send(302,"text/plain","");
  });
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
void saveControls() {
  if (!editable()) return;
  double value;
  if (numberArg("app",1,3,value,true)) chooseApp(value);
  else if (numberArg("brightness",1,100,value,true)) {
    cfg.brightness = value;
    setBacklight(cfg.brightness);
    prefs.putUChar("brightness",cfg.brightness);
  } else return reject("Invalid control");
  reply();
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
  if (moved || cfg.radius != radius) {
    radarTime = nextRadar = 0;
    radarStatus = "Idle";
  }
  if (moved || icao != cfg.icao) {
    weatherTime = nextWeather = 0;
    weatherStatus = "Idle";
  }
  cfg.lat = lat; cfg.lon = lon; cfg.radius = radius; cfg.tz = tz;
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
  dirty = true;
}
void uploadChunk() {
  HTTPUpload &u = server.upload();
  if (u.status == UPLOAD_FILE_START) {
    if (!server.authenticate("admin",deviceKey.c_str()) || server.header("X-AeroCube")!="1") return;
    if (updateBusy()) { uploadError = "Updater busy"; return; }
    uploadError = "";
    long bytes = server.header("X-Size").toInt();
    const auto *slot = esp_ota_get_next_update_partition(nullptr);
    if (!u.filename.endsWith(".bin") || bytes <= 0 || !slot || size_t(bytes)>slot->size) {
      uploadError = "Select a .bin that fits the OTA slot";
      return;
    }
    expectedBytes = bytes;
    if (!Update.begin(expectedBytes,U_FLASH)) { uploadError = Update.errorString(); return; }
    webBusy = true;
    showUpdate("Local OTA",0);
  } else if (webBusy && u.status == UPLOAD_FILE_WRITE) {
    if (Update.write(u.buf,u.currentSize) != u.currentSize) return stopUpload(Update.errorString());
    int percent = (u.totalSize + u.currentSize) * 100 / expectedBytes;
    if (percent / 5 != int(u.totalSize * 100 / expectedBytes) / 5) showUpdate("Local OTA",percent);
  } else if (webBusy && u.status == UPLOAD_FILE_ABORTED) {
    stopUpload("Upload interrupted");
  }
}
void finishUpload() {
  if (!authorized()) return;
  HTTPUpload &u = server.upload();
  if (!webBusy) return reject(uploadError.length() ? uploadError : String("No firmware uploaded"));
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
void dashboardRoutes() {
  collectHeaders();
  server.on("/",HTTP_GET,[](){ if (authorized()) page(DASHBOARD_PAGE); });
  server.on("/status",HTTP_GET,sendStatus);
  server.on("/control",HTTP_POST,saveControls);
  server.on("/settings",HTTP_POST,saveSettings);
  server.on("/reset",HTTP_POST,[](){
    if (!editable()) return;
    prefs.remove("wifi_ssid");
    prefs.remove("wifi_pass");
    reply("Wi-Fi forgotten. Rebooting into AeroCube-Setup...");
    rebootSoon();
  });
  server.on("/check",HTTP_POST,[](){ queueUpdate(CHECK); });
  server.on("/install",HTTP_POST,[](){ queueUpdate(INSTALL); });
  server.on("/update",HTTP_GET,[](){ if (authorized()) page(UPLOAD_PAGE); });
  server.on("/update",HTTP_POST,finishUpload,uploadChunk);
}
