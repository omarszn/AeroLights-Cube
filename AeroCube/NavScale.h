#pragma once

namespace NavScale {
constexpr int minNm = 5, maxNm = 320, defaultNm = 40;
constexpr int arcRadius = 134;
inline bool valid(int nm) {
  for (int range = minNm; range <= maxNm; range *= 2)
    if (range == nm) return true;
  return false;
}
inline int step(int nm, bool closer, bool wrap = false) {
  if (closer) return nm > minNm ? nm/2 : (wrap ? maxNm : minNm);
  return nm < maxNm ? nm*2 : maxNm;
}
inline int distancePixels(float distance, int range) {
  if (!(distance >= 0 && distance <= range)) return -1;
  return int(distance * float(arcRadius) / range + 0.5f);
}
// Route legs can end thousands of pixels off screen, and pixel-stepping such a
// line would stall the frame. Trim the segment to the box first (Liang-Barsky).
inline bool clip(float &ax, float &ay, float &bx, float &by,
                 float left, float top, float right, float bottom) {
  const float dx = bx-ax, dy = by-ay;
  float t0 = 0, t1 = 1;
  const float p[] = {-dx, dx, -dy, dy}, q[] = {ax-left, right-ax, ay-top, bottom-ay};
  for (int i = 0; i < 4; ++i) {
    if (p[i] == 0) { if (q[i] < 0) return false; continue; }
    const float t = q[i]/p[i];
    if (p[i] < 0) { if (t > t1) return false; if (t > t0) t0 = t; }
    else { if (t < t0) return false; if (t < t1) t1 = t; }
  }
  bx = ax+t1*dx; by = ay+t1*dy;
  ax += t0*dx; ay += t0*dy;
  return true;
}
}
