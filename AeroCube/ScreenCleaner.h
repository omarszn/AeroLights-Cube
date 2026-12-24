#pragma once
#include "CleanerPlan.h"

// Image retention fix: full-screen solid colours with no text, so cleaning
// never introduces new static pixels. The active app keeps running underneath
// and is shown again, at the saved brightness, when the cleaner stops.
struct ScreenCleaner {
  std::atomic<bool> active{false};
  uint8_t mode = CleanerPlan::Cycle, brightness = CleanerPlan::defaultBrightness;
  uint32_t startedAt = 0, durationMs = 0;
  int shown = -1;
  uint32_t paintedAt = 0;
} cleaner;

bool cleaning() { return cleaner.active.load(); }
uint32_t cleanerElapsed() { return millis() - cleaner.startedAt; }
int32_t cleanerRemaining() { return CleanerPlan::remaining(cleaner.durationMs, cleanerElapsed()); }

void startCleaner(uint8_t mode, uint32_t minutes, uint8_t brightness) {
  cleaner.active = false;
  cleaner.mode = mode;
  cleaner.brightness = brightness;
  cleaner.durationMs = minutes * 60000UL;
  cleaner.startedAt = millis();
  cleaner.shown = -1;
  cleaner.active = true;
  setBacklight(brightness);
}

void stopCleaner() {
  if (!cleaner.active.exchange(false)) return;
  setBacklight(cfg.brightness);
  dirty = true;
}

void serviceCleaner() {
  if (cleaning() && cleaner.durationMs && cleanerElapsed() >= cleaner.durationMs) stopCleaner();
}

// The caller holds the frame lock. Fill only when the colour changes, plus once
// a second so the panel recovers if an update message was drawn over it.
void paintCleaner() {
  static constexpr uint16_t colours[] = {TFT_WHITE, TFT_RED, TFT_GREEN, TFT_BLUE};
  const int colour = CleanerPlan::colour(cleaner.mode, cleanerElapsed());
  if (colour == cleaner.shown && millis() - cleaner.paintedAt < 1000) return;
  tft.fillScreen(colours[colour]);
  cleaner.shown = colour;
  cleaner.paintedAt = millis();
}
