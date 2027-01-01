#pragma once

// North-up airport map and weather radar for the navigation screen.
// The PC bridge rasterizes both layers and uploads them in 1,000-byte strips.
constexpr int ndMapBytes = 10000;
uint8_t *ndMap = nullptr;
uint8_t *ndWx = nullptr;
uint8_t *ndMapBuild = nullptr;
uint8_t *ndWxBuild = nullptr;
size_t ndMapGot = 0, ndWxGot = 0;
float ndMapLat = 0, ndMapLon = 0;
int ndMapRange = 0;
bool ndMapReady = false, ndWxReady = false;

inline uint8_t packedLevel(const uint8_t *pixels, int x, int y) {
  if (!pixels || x < 0 || y < 0 || x > 199 || y > 199) return 0;
  const int p = y * 200 + x;
  return (pixels[p / 4] >> ((p % 4) * 2)) & 3;
}

inline bool airportView(const Flight &data, bool on) {
  if (!on || !data.hasPos) return false;
  return data.onGround || data.speed < 40 || (data.altitude < 2500 && data.speed < 180);
}

inline int ndViewRange(const Flight &data, bool on) {
  if (!airportView(data, on)) return cfg.navRange;
  return (data.onGround || data.speed < 40) ? 1 : 2;
}

// Heading-up sample of a north-up 200x200 layer centered on the uploaded fix.
void drawNdLayer(const Flight &data, int range, const uint8_t *layer, bool weather) {
  if (!layer || range <= 0) return;
  const float northNm = (data.lat - ndMapLat) * 60.f;
  const float eastNm = (data.lon - ndMapLon) * 60.f * cosf(radians(data.lat));
  const float hdg = radians(data.heading);
  const float ch = cosf(hdg), sh = sinf(hdg);
  const float mapPx = 100.f / ndMapRange;
  const float screenPx = float(NavScale::arcRadius) / range;
  const uint16_t ground[] = {0, 0x2104, 0x4A69, TFT_WHITE};
  const uint16_t rain[] = {0, 0x07E0, 0xFE40, 0xF800};
  const int firstRow = max(gfx.top, gfx.clipTop), lastRow = min(gfx.top + BAND_ROWS, gfx.clipBottom);
  for (int y = firstRow; y < lastRow; ++y) {
    for (int x = 0; x < 240; ++x) {
      const float right = (x - 120) / screenPx;
      const float ahead = (180 - y) / screenPx;
      const float east = eastNm + right * ch + ahead * sh;
      const float north = northNm + ahead * ch - right * sh;
      const int mx = 100 + lroundf(east * mapPx);
      const int my = 100 - lroundf(north * mapPx);
      const uint8_t level = packedLevel(layer, mx, my);
      if (!level) continue;
      gfx.drawPixel(x, y, weather ? rain[level] : ground[level]);
    }
  }
}

void drawNdSurface(const Flight &data, bool on, int range) {
  if (!on || !data.hasPos || ndMapRange <= 0) return;
  if (ndMapReady) drawNdLayer(data, range, ndMap, false);
  if (ndWxReady) drawNdLayer(data, range, ndWx, true);
}
