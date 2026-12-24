#pragma once
#include "RadarAtlas.h"

// Use flash directly for the bundled area. Only other locations need a RAM
// tile; never mount or format the manufacturer's filesystem for map storage.
const uint8_t *mapPixels = nullptr;
uint8_t *customMap = nullptr;
uint32_t mapGeneration = 1;
size_t mapReceived = 0;

void selectMap() {
  ++mapGeneration;
  mapPixels = nullptr;
  mapReceived = 0;
  if (customMap) { free(customMap); customMap = nullptr; }
  if (fabsf(cfg.lat-Atlas::lat)<=0.0005f && fabsf(cfg.lon-Atlas::lon)<=0.0005f) {
    for (unsigned i=0; i<sizeof(Atlas::ranges)/sizeof(Atlas::ranges[0]); ++i) {
      if (Atlas::ranges[i]==cfg.radius) {
        mapPixels = Atlas::pixels[i];
        return;
      }
    }
  }
#ifdef ARDUINO
  if (prefs.getBytesLength("mapBlob")==Atlas::bytes &&
      fabsf(prefs.getFloat("mapLat",999)-cfg.lat)<=0.0005f &&
      fabsf(prefs.getFloat("mapLon",999)-cfg.lon)<=0.0005f &&
      prefs.getInt("mapRad",0)==cfg.radius) {
    customMap = static_cast<uint8_t *>(malloc(Atlas::bytes));
    if (customMap && prefs.getBytes("mapBlob",customMap,Atlas::bytes)==Atlas::bytes)
      mapPixels = customMap;
    else { free(customMap); customMap = nullptr; }
  }
#endif
}

inline void persistCustomMap(const uint8_t *pixels) {
#ifdef ARDUINO
  // Keep only one 10 KB map blob in the 20 KB NVS partition.
  prefs.remove("mapBlob");
  if (prefs.putBytes("mapBlob",pixels,Atlas::bytes)==Atlas::bytes) {
    prefs.putFloat("mapLat",cfg.lat);
    prefs.putFloat("mapLon",cfg.lon);
    prefs.putInt("mapRad",cfg.radius);
  }
#else
  (void)pixels;
#endif
}

int zoomRange(bool closer) {
  int last = 1;
  for (int range : Atlas::ranges) {
    if (closer && range >= cfg.radius) return last;
    if (!closer && range > cfg.radius) return range;
    last = range;
  }
  return last;
}
