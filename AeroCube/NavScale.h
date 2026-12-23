#pragma once

namespace NavScale {
constexpr int minNm = 5, maxNm = 320, defaultNm = 40;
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
  return int(distance * 144.f / range + 0.5f);
}
}
