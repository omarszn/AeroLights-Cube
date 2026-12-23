#pragma once
#include <stddef.h>
#include <stdint.h>

// ESP image header (24 bytes), first segment header (8), then esp_app_desc_t.
// This is a preflight check, not proof of origin. IDF verifies the full image.
inline bool cubeImageHeader(const uint8_t *data, size_t size) {
  return size >= 36 && data[0] == 0xe9 && data[1] > 0 && data[1] <= 16 &&
         data[12] == 0 && data[13] == 0 &&
         data[32] == 0x32 && data[33] == 0x54 && data[34] == 0xcd && data[35] == 0xab;
}
