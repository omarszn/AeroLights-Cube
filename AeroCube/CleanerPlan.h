#pragma once
#include <stdint.h>

// Screen cleaner timing, kept free of Arduino types so it can be tested on a PC.
namespace CleanerPlan {
enum Mode : uint8_t { Cycle, White };
constexpr uint32_t stepMs = 4000;            // each solid colour in the cycle
constexpr uint8_t defaultBrightness = 50;    // keeps the backlight cool for long runs

// Index into white, red, green, blue.
inline uint8_t colour(uint8_t mode, uint32_t elapsedMs) {
  return mode == White ? 0 : uint8_t(elapsedMs / stepMs % 4);
}

inline bool valid(int mode, int minutes, int brightness) {
  return (mode == Cycle || mode == White) && (minutes == 0 || minutes == 15 || minutes == 30) &&
         brightness >= 10 && brightness <= 100;
}

// Whole seconds left, rounded up; -1 for a continuous run (durationMs == 0).
inline int32_t remaining(uint32_t durationMs, uint32_t elapsedMs) {
  if (!durationMs) return -1;
  return elapsedMs >= durationMs ? 0 : int32_t((durationMs - elapsedMs + 999) / 1000);
}
}
