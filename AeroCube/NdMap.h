#pragma once

// Weather radar for the navigation screen.
// The PC bridge rasterizes a north-up 200x200 layer and uploads it in 1,000-byte strips.
constexpr int ndMapBytes = 10000;
constexpr uint32_t ndSweepMs = 4000;
uint8_t *ndWx = nullptr;
uint8_t *ndWxBuild = nullptr;
size_t ndWxGot = 0;
float ndMapLat = 0, ndMapLon = 0;
int ndMapRange = 0;
float ndBuildLat = 0, ndBuildLon = 0;
int ndBuildRange = 0;
bool ndWxReady = false;

inline uint8_t packedLevel(const uint8_t *pixels, int x, int y) {
  if (!pixels || x < 0 || y < 0 || x > 199 || y > 199) return 0;
  const int p = y * 200 + x;
  return (pixels[p / 4] >> ((p % 4) * 2)) & 3;
}

inline int ndViewRange(const Flight &data, bool on) {
  return cfg.navRange;
}

inline void showNdWeather() {
  memcpy(ndWx, ndWxBuild, ndMapBytes);
  ndMapLat = ndBuildLat;
  ndMapLon = ndBuildLon;
  ndMapRange = ndBuildRange;
  ndWxReady = true;
}

inline float ndBeamAngle() {
  return float(frameMs % ndSweepMs) * (6.28318531f / ndSweepMs);
}

inline uint8_t sampleNdWeather(const Flight &data, int range, const uint8_t *layer,
                               float lat0, float lon0, int mapRange, int x, int y) {
  if (!layer || range <= 0 || mapRange <= 0) return 0;
  const float northNm = (data.lat - lat0) * 60.f;
  const float eastNm = (data.lon - lon0) * 60.f * cosf(radians(data.lat));
  const float hdg = radians(data.heading);
  const float ch = cosf(hdg), sh = sinf(hdg);
  const float mapPx = 100.f / mapRange;
  const float screenPx = float(NavScale::arcRadius) / range;
  const float right = (x - 120) / screenPx;
  const float ahead = (180 - y) / screenPx;
  const float east = eastNm + right * ch + ahead * sh;
  const float north = northNm + ahead * ch - right * sh;
  const int mx = 100 + lroundf(east * mapPx);
  const int my = 100 - lroundf(north * mapPx);
  return packedLevel(layer, mx, my);
}

inline uint16_t ndLift(uint16_t color, int fade) {
  const int r = min(255, ((color >> 11) & 31) * 8 + fade * 6);
  const int g = min(255, ((color >> 5) & 63) * 4 + fade * 6);
  const int b = min(255, (color & 31) * 8 + fade * 6);
  return uint16_t((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
}

// Same beam, trail and fade as the ADS-B radar sweep.
void drawNdWeather(const Flight &data, int range) {
  if (!ndWx || range <= 0 || ndMapRange <= 0) return;
  const float angle = ndBeamAngle();
  const int sx = lroundf(256 * sinf(angle)), sy = -lroundf(256 * cosf(angle));
  const uint16_t rain[] = {0, 0x07E0, 0xFE40, 0xF800};
  const int firstRow = max(gfx.top, gfx.clipTop), lastRow = min(gfx.top + BAND_ROWS, gfx.clipBottom);
  for (int y = firstRow; y < lastRow; ++y) {
    for (int x = 0; x < 240; ++x) {
      const int dx = x - 120, dy = y - 180;
      if (dx * dx + dy * dy > NavScale::arcRadius * NavScale::arcRadius) continue;
      const uint8_t level = sampleNdWeather(data, range, ndWx, ndMapLat, ndMapLon, ndMapRange, x, y);
      if (!level) continue;
      uint16_t color = rain[level];
      const int along = dx * sx + dy * sy, behind = dx * sy - dy * sx;
      if (along > 0 && behind >= 0 && behind < along * 2) {
        const int fade = 16 - (behind * 8 / along);
        color = ndLift(color, (fade + ((x & 1) * 2 + (y & 1))) / 4);
      }
      gfx.drawPixel(x, y, color);
    }
  }
}

void drawNdBeam(const Flight &data, bool on) {
  if (!cfg.ndWeather || !on || !data.hasPos || !ndWxReady) return;
  const float angle = ndBeamAngle();
  const int sx = lroundf(256 * sinf(angle)), sy = -lroundf(256 * cosf(angle));
  gfx.drawLine(120, 180, 120 + sx * NavScale::arcRadius / 256, 180 + sy * NavScale::arcRadius / 256, 0xAFE5);
}

void drawNdSurface(const Flight &data, bool on, int range) {
  if (!cfg.ndWeather || !on || !data.hasPos || !ndWxReady) return;
  drawNdWeather(data, range);
}
