#pragma once

// Only the Arduino loop owns the SPI bus, including all OTA progress frames.
constexpr uint16_t WHITE = TFT_WHITE, CYAN = TFT_CYAN, GREEN = TFT_GREEN;
constexpr uint16_t PINK = TFT_MAGENTA, AMBER = 0xFE40, DIM = 0x8CF6;
constexpr uint16_t PANEL = 0x10E5, GRID = 0x0326, SKY = 0x449F;

void text(const String &s, int x, int y, uint16_t color, int font = 1, int datum = TL_DATUM) {
  frame.setTextDatum(datum);
  frame.setTextColor(color);
  frame.drawString(s, x, y, font);
}
void center(const String &s, int y, uint16_t color, int font = 2) {
  text(s, 120, y, color, font, MC_DATUM);
}
void showMessage(const String &title, const String &subtitle) {
  if (!displayReady) return;
  frame.fillSprite(TFT_BLACK);
  center(title, 92, WHITE, 4);
  center(subtitle, 134, CYAN);
  frame.pushSprite(0, 0);
}
void showNetwork(const String &name, const String &ip, bool portal) {
  if (!displayReady) return;
  frame.fillSprite(TFT_BLACK);
  center(portal ? "WI-FI SETUP" : "AEROCUBE   /   ONLINE", 28, portal ? AMBER : GREEN);
  center(name, 69, WHITE, 4);
  center(portal ? "Join hotspot  /  password" : "Web: admin  /  OTA password", 101, DIM);
  center(deviceKey, 128, CYAN, deviceKey.length() > 8 ? 2 : 4);
  frame.drawFastHLine(18, 158, 204, PANEL);
  center("http://" + ip + "/", 186, WHITE);
  center(portal ? "SELECT A 2.4 GHz NETWORK" : "POWER CYCLE TO VIEW KEY AGAIN", 218, DIM, 1);
  frame.pushSprite(0, 0);
}
void showUpdate(const String &source, int percent) {
  if (!displayReady) return;
  frame.fillSprite(TFT_BLACK);
  center(source, 64, CYAN, 4);
  center(String(percent) + "%", 108, WHITE, 4);
  frame.drawRect(19, 140, 202, 10, DIM);
  frame.fillRect(20, 141, percent * 2, 8, GREEN);
  center("DO NOT POWER OFF", 182, AMBER);
  frame.pushSprite(0, 0);
}

String bearing(float value) {
  char buf[5];
  snprintf(buf, sizeof(buf), "%03d", int(lroundf(value)) % 360);
  return buf;
}
int arcX(float degrees, int radius) { return 120 + lroundf(sinf(radians(degrees)) * radius); }
int arcY(float degrees, int radius) { return 185 - lroundf(cosf(radians(degrees)) * radius); }
void spoke(float a, int inner, int outer, uint16_t color) {
  frame.drawLine(arcX(a, inner), arcY(a, inner), arcX(a, outer), arcY(a, outer), color);
}
void drawND() {
  bool on = live();
  bool route = on && flight.waypoint[0];
  float hdg = on ? flight.heading : 0;
  for (int a = -90; a < 90; ++a) {
    for (int r : {74, 144})
      frame.drawLine(arcX(a,r), arcY(a,r), arcX(a+1,r), arcY(a+1,r), r == 74 ? GRID : WHITE);
  }
  if (on) {
    for (int b = 0; b < 360; b += 10) {
      float a = remainderf(b - hdg, 360);
      if (fabsf(a) > 60) continue;
      spoke(a, b % 30 ? 137 : 133, 144, WHITE);
      if (b % 30 == 0) text(String(b / 10), arcX(a,124), arcY(a,124), WHITE, 2, MC_DATUM);
    }
    float selected = remainderf(flight.selected - hdg, 360);
    for (int r = 16; r < 142; r += 10) spoke(selected, r, r + 5, CYAN);
    // Pin an off-scale bug to the appropriate edge, not the opposite bearing.
    float bug = constrain(selected, -50.f, 50.f);
    for (int side : {-1, 1}) {
      float edge = bug + side * 3;
      frame.drawLine(arcX(bug,144), arcY(bug,144), arcX(edge,151), arcY(edge,151), CYAN);
      spoke(edge, 140, 151, CYAN);
    }
    if (route) {
      float a = remainderf(flight.track - hdg, 360);
      spoke(a, 0, 144, PINK);
      frame.drawLine(121,185,arcX(a,144)+1,arcY(a,144),PINK);
    }
  }
  text("FMS1", 4, 2, GREEN);
  text("DTK " + (route ? bearing(flight.track) : String("---")), 39, 2, PINK);
  text("WPT " + String(route ? flight.waypoint : "----"), 4, 14, PINK);
  text("DIST " + (route ? String(flight.distance,1) : String("--")) + " NM", 4, 26, WHITE);
  frame.drawRect(93, 3, 54, 30, WHITE);
  center(on ? bearing(hdg) : String("---"), 18, WHITE, 4);
  frame.fillTriangle(116,33,124,33,120,40,WHITE);
  text("HDG", 234, 3, CYAN, 1, TR_DATUM);
  text(on ? bearing(flight.selected) : String("---"), 235, 14, CYAN, 2, TR_DATUM);
  text("GS  KT", 5, 135, DIM);
  text(on ? String(flight.speed) : String("---"), 5, 145, WHITE, 2);
  text("ALT FT", 5, 168, DIM);
  text(on ? String(flight.altitude) : String("-----"), 5, 178, WHITE, 2);
  if (!on) center("WAITING FOR MSFS", 94, AMBER);
  frame.fillTriangle(120,169,117,198,123,198,WHITE);
  frame.fillTriangle(120,180,103,190,137,190,WHITE);
  frame.fillTriangle(120,193,113,199,127,199,WHITE);
  frame.fillRect(0, 207, 240, 33, TFT_BLACK);
  frame.drawFastHLine(5, 208, 230, PANEL);
  const char *labels[] = {"NAV","BCN","STRB","TAXI"};
  for (int i = 0; i < 4; ++i) {
    bool lit = on && flight.lights[i];
    int x = 4 + i * 59;
    frame.fillRoundRect(x, 215, 54, 20, 9, lit ? GREEN : PANEL);
    text(labels[i], x+27, 225, lit ? TFT_BLACK : DIM, 1, MC_DATUM);
  }
}

void drawRadar() {
  constexpr int cx = 120, cy = 121, radius = 102;
  bool fresh = radarTime && millis() - radarTime < 20000;
  text("ADS-B", 5, 2, CYAN, 2);
  text(String(cfg.radius) + " NM", 235, 2, GREEN, 2, TR_DATUM);
  for (int r : {34,68,102}) frame.drawCircle(cx, cy, r, r == radius ? GREEN : GRID);
  frame.drawFastHLine(cx-radius,cy,205,GRID);
  frame.drawFastVLine(cx,cy-radius,205,GRID);
  frame.drawCircle(cx,cy,3,CYAN);
  center("N", 10, WHITE, 1);
  text("W", 5, cy-4, WHITE);
  text("E", 230, cy-4, WHITE);
  center("S", 232, WHITE, 1);
  text("adsb.fi", 4, 227, DIM);
  text(fresh ? String(radar.count) + " TGT" : "NO FEED", 235, 227, fresh ? CYAN : AMBER, 1, TR_DATUM);
  if (!fresh || !radar.count) {
    frame.fillRect(47, 84, 146, 19, TFT_BLACK);
    center(!timeReady() ? "SYNCING TIME" : fresh ? "NO TRAFFIC" : "AWAITING ADS-B", 94, DIM);
    return;
  }
  // Reserve label rectangles nearest-first; keep every target visible in a cluster.
  int lx[12], ly[12], labels = 0;
  for (int i = 0; i < radar.count && labels < 12; ++i) {
    const Target &p = radar.aircraft[i];
    int x = cx + roundf(p.x * radius), y = cy + roundf(p.y * radius);
    int left = x > 181 ? x - 54 : x + 5;
    int top = y > 202 ? y - 18 : y - 8;
    bool clear = top >= 18;
    for (int j = 0; j < labels; ++j)
      if (abs(lx[j]-left) < 51 && abs(ly[j]-top) < 19) clear = false;
    if (!clear) continue;
    lx[labels] = left;
    ly[labels++] = top;
    text(p.id, left, top, CYAN);
    char fl[12];
    snprintf(fl, sizeof(fl), "FL%03d", int(roundf(p.altitude / 100.f)));
    text(p.altitude < 0 ? "----" : fl, left, top+9, GREEN);
  }
  for (int i = 0; i < radar.count; ++i) {
    const Target &p = radar.aircraft[i];
    int x = cx + roundf(p.x * radius), y = cy + roundf(p.y * radius);
    if (p.course >= 0)
      frame.drawLine(x,y,x+roundf(10*sinf(radians(p.course))),y-roundf(10*cosf(radians(p.course))),GREEN);
    frame.fillRect(x-1, y-1, 4, 4, WHITE);
  }
}

void drawClock() {
  time_t now = time(nullptr), local = now + lroundf(cfg.tz * 3600);
  struct tm utcTm, localTm;
  gmtime_r(&now, &utcTm);
  gmtime_r(&local, &localTm);
  char date[32], clock[12], utc[12], zone[20];
  strftime(date, sizeof(date), "%a  %d %b %Y", &localTm);
  strftime(clock, sizeof(clock), "%H:%M", &localTm);
  strftime(utc, sizeof(utc), "%H:%M:%S", &utcTm);
  int off = abs(int(lroundf(cfg.tz * 60)));
  snprintf(zone, sizeof(zone), "UTC%c%02d:%02d", cfg.tz < 0 ? '-' : '+', off / 60, off % 60);
  text("LOCAL", 12, 9, CYAN, 2);
  text(zone, 228, 9, DIM, 2, TR_DATUM);
  if (timeReady()) center(clock, 57, WHITE, 7);
  else center("SYNCING TIME", 57, AMBER, 4);
  center(timeReady() ? date : "NTP", 96, DIM);
  frame.drawRoundRect(10, 112, 220, 36, 6, SKY);
  text("ZULU", 21, 122, CYAN, 2);
  text(timeReady() ? utc : "--:--:--", 217, 130, WHITE, 4, MR_DATUM);
  bool fresh = weatherTime && millis() - weatherTime < 1800000;
  text(cfg.icao[0] ? String(cfg.icao) + " METAR" : String("OPEN-METEO"), 12, 159, GREEN, 2);
  text(fresh ? String((millis()-weatherTime)/60000) + "m ago" : "NO DATA", 228, 162, DIM, 1, TR_DATUM);
  if (!fresh) { center("Awaiting weather", 204, DIM); return; }
  text(String(weather.temp,1) + " C", 12, 180, WHITE, 4);
  text("RH " + String(weather.humidity,0) + "%", 228, 185, WHITE, 2, TR_DATUM);
  String dir = weather.direction < 0 ? "VRB" : bearing(weather.direction);
  text(dir + "/" + String(weather.wind) + " KT", 12, 215, CYAN, 2);
  text("QNH " + String(weather.pressure,0), 228, 215, CYAN, 2, TR_DATUM);
}

void drawApp() {
  frame.fillSprite(TFT_BLACK);
  if (activeApp == ND) drawND();
  else if (activeApp == RADAR) drawRadar();
  else drawClock();
  if (brightnessAt && millis() - brightnessAt < 1050) {
    frame.fillRoundRect(47, 99, 146, 42, 8, PANEL);
    center("Brightness " + String(cfg.brightness) + "%", 120, WHITE);
  }
  frame.pushSprite(0, 0);
}
