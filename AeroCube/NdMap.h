#pragma once

// Weather radar for the navigation screen.
// The PC bridge rasterizes a north-up 200x200 layer and uploads it in 1,000-byte strips.
constexpr int ndMapBytes = 10000;
uint8_t *ndWx = nullptr;
uint8_t *ndWxBuild = nullptr;
size_t ndWxGot = 0;
float ndMapLat = 0, ndMapLon = 0;
int ndMapRange = 0;
bool ndWxReady = false;

inline uint8_t packedLevel(const uint8_t *pixels, int x, int y) {
  if (!pixels || x < 0 || y < 0 || x > 199 || y > 199) return 0;
  const int p = y * 200 + x;
  return (pixels[p / 4] >> ((p % 4) * 2)) & 3;
}

inline int ndViewRange(const Flight &data, bool on) {
  return cfg.navRange;
}

// Heading-up sample of a north-up 200x200 layer centered on the uploaded fix.
void drawNdWeather(const Flight &data, int range) {
  if (!ndWx || range <= 0 || ndMapRange <= 0) return;
  const float northNm = (data.lat - ndMapLat) * 60.f;
  const float eastNm = (data.lon - ndMapLon) * 60.f * cosf(radians(data.lat));
  const float hdg = radians(data.heading);
  const float ch = cosf(hdg), sh = sinf(hdg);
  const float mapPx = 100.f / ndMapRange;
  const float screenPx = float(NavScale::arcRadius) / range;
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
      const uint8_t level = packedLevel(ndWx, mx, my);
      if (!level) continue;
      gfx.drawPixel(x, y, rain[level]);
    }
  }
}

void drawNdSurface(const Flight &data, bool on, int range) {
  if (!on || !data.hasPos || !ndWxReady) return;
  drawNdWeather(data, range);
}
