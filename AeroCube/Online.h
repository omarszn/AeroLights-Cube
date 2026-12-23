#pragma once

// One HTTPS connection at a time. The worker owns work/result from notification
// until it publishes done. Progress is the only live, shared value.
enum Job { IDLE, TRAFFIC, METAR, CHECK, INSTALL };
using Release = AeroOTA::Release;
Release latest;
struct Work {
  Job kind;
  Settings settings;
  Release release;
} work;
struct Result {
  String error;
  Scope scope;
  Weather wx;
  Release release;
} result;
TaskHandle_t worker = nullptr;
std::atomic<bool> done(false);
std::atomic<int> progress(0);
Job current = IDLE, pending = IDLE;
uint32_t nextWeather = 0;
String weatherStatus = "Idle";
bool installing() { return pending == INSTALL || current == INSTALL; }
bool updateBusy() { return pending != IDLE || current == CHECK || current == INSTALL || webBusy || ideBusy; }

// NetworkClientSecure can return -1 between TLS records even while connected.
// Buffer small JSON reads and wait for the next record, with a bounded idle time.
class BodyReader {
  NetworkClient &client;
  uint8_t buffer[1024];
  size_t pos = 0, used = 0;
  bool refill() {
    if (pos < used) return true;
    uint32_t start = millis();
    do {
      int available = client.available();
      if (available > 0) {
        int n = client.read(buffer, min(size_t(available),sizeof(buffer)));
        if (n > 0) { pos = 0; used = n; return true; }
      } else if (!client.connected()) return false;
      delay(2);
    } while (millis() - start < 8000);
    return false;
  }
public:
  explicit BodyReader(NetworkClient &source) : client(source) {}
  int peek() { return refill() ? buffer[pos] : -1; }
  int read() { return refill() ? buffer[pos++] : -1; }
  size_t readBytes(char *dest, size_t length) {
    size_t copied = 0;
    while (copied < length && refill()) {
      size_t n = min(length-copied,used-pos);
      memcpy(dest+copied,buffer+pos,n);
      pos += n;
      copied += n;
    }
    return copied;
  }
};

struct Request {
  WiFiClientSecure tls;
  HTTPClient http;
  int status = 0;
  bool get(const String &url) {
    tls.useBuiltinCACertBundle();
    tls.setHandshakeTimeout(10);
    http.useHTTP10(true);  // stream JSON without HTTP/1.1 chunk framing
    http.setTimeout(8000);
    http.setConnectTimeout(6000);
    http.setUserAgent("AeroCube/" FW_VERSION " (github.com/" GITHUB_REPO ")");
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    if (!http.begin(tls, url)) return false;
    status = http.GET();
    return status == HTTP_CODE_OK;
  }
  String error() const { return "HTTP " + String(status); }
  ~Request() { http.end(); }
};

float rangeSquared(const Target &p) { return p.x*p.x + p.y*p.y; }
void addAircraft(JsonObjectConst a, const Settings &s) {
  if (!validNumber(a["lat"], -90, 90) || !validNumber(a["lon"], -180, 180) ||
      a["alt_baro"] == "ground" || (a["seen_pos"] | 0.f) > 60) return;
  // Great-circle distance and initial bearing, north up, including the dateline.
  float lat = radians(a["lat"].as<float>()), origin = radians(s.lat);
  float dlon = radians(a["lon"].as<float>() - s.lon);
  float east = sinf(dlon) * cosf(lat);
  float north = cosf(origin)*sinf(lat) - sinf(origin)*cosf(lat)*cosf(dlon);
  float z = sinf(origin)*sinf(lat) + cosf(origin)*cosf(lat)*cosf(dlon);
  float xy = hypotf(east, north);
  float distance = 3440.065f * atan2f(xy, z) / s.radius;
  if (distance > 1) return;
  float scale = xy > 0 ? distance / xy : 0;
  Target p{east*scale, -north*scale, a["track"] | -1.f, a["alt_baro"] | -1, {}};
  String id = a["flight"] | "";
  id.trim();
  if (!id.length()) id = a["hex"] | "????";
  id.toUpperCase();
  id.toCharArray(p.id, sizeof(p.id));
  Scope &scope = result.scope;
  int pos = scope.count;
  while (pos > 0 && rangeSquared(scope.aircraft[pos-1]) > distance*distance) {
    if (pos < 48) scope.aircraft[pos] = scope.aircraft[pos-1];
    --pos;
  }
  if (pos < 48) {
    scope.aircraft[pos] = p;
    if (scope.count < 48) ++scope.count;
  }
}

String fetchTraffic(const Settings &s) {
  static bool useV3 = false;
  Request r;
  String url = String("https://opendata.adsb.fi/api/") + (useV3 ? "v3" : "v2") +
               "/lat/" + String(s.lat,5) + "/lon/" + String(s.lon,5) + "/dist/" + String(s.radius);
  if (!r.get(url)) {
    if (r.status == 404 || r.status == 410) useV3 = true;
    return r.error();
  }
  // v2: aircraft[], v3: ac[]. Never retain a whole regional JSON feed.
  BodyReader stream(r.http.getStream());
  String prefix;
  int c;
  while (prefix.length() < 512 && (c = stream.read()) >= 0 && c != '[') prefix += char(c);
  if (c != '[' || (prefix.indexOf("\"aircraft\"") < 0 && prefix.indexOf("\"ac\"") < 0))
    return "Unexpected ADS-B response";
  JsonDocument filter, aircraft;
  for (const char *key : {"lat","lon","alt_baro","track","flight","hex","seen_pos"}) filter[key] = true;
  result.scope.count = 0;
  while ((c = stream.peek()) >= 0) {
    if (c == ']') return "";
    if (c == ',' || isspace(c)) { stream.read(); continue; }
    if (c != '{') return "Invalid aircraft list";
    // ArduinoJson consumes through the closing brace of a single object.
    if (deserializeJson(aircraft, stream, DeserializationOption::Filter(filter))) return "Incomplete aircraft";
    addAircraft(aircraft.as<JsonObjectConst>(), s);
  }
  return "Incomplete ADS-B feed";
}

String fetchWeather(const Settings &s) {
  bool metar = s.icao[0];
  String url = metar
    ? String("https://aviationweather.gov/api/data/metar?format=json&ids=") + s.icao
    : String("https://api.open-meteo.com/v1/forecast?latitude=") + String(s.lat,5) +
      "&longitude=" + String(s.lon,5) +
      "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,wind_direction_10m,pressure_msl,cloud_cover&wind_speed_unit=kn";
  Request r;
  if (!r.get(url)) return r.error();
  JsonDocument doc;
  BodyReader body(r.http.getStream());
  if (deserializeJson(doc, body)) return "Invalid weather response";
  Weather &w = result.wx;
  if (metar) {
    JsonObjectConst m = doc[0].as<JsonObjectConst>();
    if (!validNumber(m["temp"],-100,70) || !validNumber(m["dewp"],-110,70) ||
        !validNumber(m["altim"],800,1150) || !validNumber(m["wspd"],0,300)) return "Incomplete METAR";
    w.temp = m["temp"];
    float dew = m["dewp"];
    w.humidity = fminf(100, 100*expf(17.625f*(dew/(243.04f+dew)-w.temp/(243.04f+w.temp))));
    w.pressure = m["altim"];
    w.wind = m["wspd"];
    w.direction = m["wdir"] | -1;
    // Highest reported layer, in oktas: FEW 1-2, SCT 3-4, BKN 5-7, OVC 8.
    const String cover = m["cover"] | "";
    w.oktas = cover=="OVC" || cover=="OVX" ? 8 : cover=="BKN" ? 6 : cover=="SCT" ? 4 :
              cover=="FEW" ? 2 : cover=="CAVOK" || cover=="SKC" || cover=="CLR" ||
              cover=="NSC" || cover=="NCD" ? 0 : -1;
  } else {
    JsonObjectConst m = doc["current"].as<JsonObjectConst>();
    if (!validNumber(m["temperature_2m"],-100,70) || !validNumber(m["relative_humidity_2m"],0,100) ||
        !validNumber(m["pressure_msl"],800,1150) || !validNumber(m["wind_speed_10m"],0,300) ||
        !validNumber(m["wind_direction_10m"],0,360)) return "Incomplete forecast";
    w.temp = m["temperature_2m"];
    w.humidity = m["relative_humidity_2m"];
    w.pressure = m["pressure_msl"];
    w.wind = lroundf(m["wind_speed_10m"].as<float>());
    w.direction = m["wind_direction_10m"];
    w.oktas = validNumber(m["cloud_cover"],0,100) ? int(lroundf(m["cloud_cover"].as<float>()/12.5f)) : -1;
  }
  return "";
}

void onlineTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    switch (work.kind) {
      case TRAFFIC: result.error = fetchTraffic(work.settings); break;
      case METAR: result.error = fetchWeather(work.settings); break;
      case CHECK: result.error = AeroOTA::lookup(result.release); break;
      case INSTALL:
        result.error = AeroOTA::install(work.release, [](int pct, int) { progress.store(pct); });
        break;
      default: break;
    }
    done.store(true);
  }
}
void startWorker() {
  // TLS handshakes and JSON parsing take hundreds of milliseconds of CPU.
  // Keep them on the network core so the display loop on core 1 stays smooth.
  if (xTaskCreatePinnedToCore(onlineTask,"AeroHTTPS",14336,nullptr,1,&worker,0) != pdPASS) {
    worker = nullptr;
    updateMessage = "Insufficient memory for HTTPS";
  }
}
void launch(Job job) {
  current = work.kind = job;
  work.settings = cfg;
  if (job == INSTALL) work.release = latest;
  done.store(false);
  xTaskNotifyGive(worker);
}
void serviceWorker() {
  static int shown = -1;
  if (!worker) return;
  uint32_t now = millis();
  if (current != IDLE && done.load()) {
    bool ok = !result.error.length();
    bool sameArea = cfg.lat == work.settings.lat && cfg.lon == work.settings.lon;
    if (current == TRAFFIC && sameArea && cfg.radius == work.settings.radius) {
      radarStatus = ok ? "Live" : result.error;
      if (ok) { radar = result.scope; radarTime = now; }
      else nextRadar = now + (result.error == "HTTP 429" ? 60000 : 10000);
    } else if (current == METAR && sameArea && !strcmp(cfg.icao,work.settings.icao)) {
      weatherStatus = ok ? "Updated" : result.error;
      if (ok) { weather = result.wx; weatherTime = now; }
      nextWeather = now + (ok ? 600000 : 60000);
    } else if (current == CHECK) {
      latest = ok ? result.release : Release{};
      updateMessage = !ok ? result.error : latest.url.length() ? "Available: " + latest.tag : "Up to date";
    } else if (current == INSTALL) {
      updateMessage = ok ? "Installed. Rebooting..." : result.error;
      if (ok) { showUpdate("GitHub OTA",100); rebootSoon(); }
      shown = -1;
    }
    current = IDLE;
    dirty = true;
  }
  if (installing() && shown != progress.load()) {
    shown = progress.load();
    showUpdate("GitHub OTA",shown);
  }
  if (current != IDLE || rebooting) return;
  if (pending != IDLE) {
    launch(pending);
    pending = IDLE;
  } else if (WiFi.status() == WL_CONNECTED && timeReady()) {
    if (viewing(RADAR) && (!nextRadar || due(nextRadar))) {
      nextRadar = now + 8000;
      launch(TRAFFIC);
    } else if (viewing(CLOCK_APP) && (!nextWeather || due(nextWeather))) {
      launch(METAR);
    }
  }
}
