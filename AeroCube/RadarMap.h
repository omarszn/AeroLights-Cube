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
  if (fabsf(cfg.lat-Atlas::lat)>0.00001f || fabsf(cfg.lon-Atlas::lon)>0.00001f) return;
  for (unsigned i=0; i<sizeof(Atlas::ranges)/sizeof(Atlas::ranges[0]); ++i) {
    if (Atlas::ranges[i]==cfg.radius) {
      mapPixels = Atlas::pixels[i];
      return;
    }
  }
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
