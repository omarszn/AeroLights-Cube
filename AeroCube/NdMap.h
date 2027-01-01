#pragma once

// Weather radar for the navigation screen.
// The PC bridge rasterizes a north-up 200x200 layer and uploads it in 1,000-byte strips.
constexpr int ndMapBytes = 10000;
constexpr uint32_t ndSweepMs = 2400;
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
  return float(frameMs % ndSweepMs) / ndSweepMs * 6.2831853f;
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

// Heading-up weather with a continuous radar beam.
void drawNdWeather(const Flight &data, int range) {
  if (!ndWx || range <= 0 || ndMapRange <= 0) return;
  const float beam = ndBeamAngle();
  const uint16_t rain[] = {0, 0x07E0, 0xFE40, 0xF800};
  const uint16_t lit[] = {0, 0xAFE5, 0xFFE0, 0xFBE0};
  const int firstRow = max(gfx.top, gfx.clipTop), lastRow = min(gfx.top + BAND_ROWS, gfx.clipBottom);
  for (int y = firstRow; y < lastRow; ++y) {
    for (int x = 0; x < 240; ++x) {
      const int dx = x - 120, dy = y - 180;
      if (dx * dx + dy * dy > NavScale::arcRadius * NavScale::arcRadius) continue;
      const uint8_t level = sampleNdWeather(data, range, ndWx, ndMapLat, ndMapLon, ndMapRange, x, y);
      if (!level) continue;
      float ang = atan2f(float(dx), float(-dy));
      if (ang < 0) ang += 6.2831853f;
      float behind = beam - ang;
      if (behind < 0) behind += 6.2831853f;
      gfx.drawPixel(x, y, behind < 0.45f ? lit[level] : rain[level]);
    }
  }
}

void drawNdBeam(const Flight &data, bool on) {
  if (!on || !data.hasPos || !ndWxReady) return;
  const float beam = ndBeamAngle();
  const int x2 = 120 + lroundf(sinf(beam) * NavScale::arcRadius);
  const int y2 = 180 - lroundf(cosf(beam) * NavScale::arcRadius);
  gfx.drawLine(120, 180, x2, y2, 0xAFE5);
}

void drawNdSurface(const Flight &data, bool on, int range) {
  if (!on || !data.hasPos || !ndWxReady) return;
  drawNdWeather(data, range);
}
