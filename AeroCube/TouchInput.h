#pragma once
#include <stdint.h>

// Classic ESP32 T9 reads lower on contact. Keep thresholds relative to the
// individual pad, and freeze baseline tracking from first contact to release.
class TouchInput {
public:
  enum Event { None, Tap, Hold };
  static constexpr uint32_t holdMs = 800;
  static constexpr uint32_t debounceMs = 25;
  static constexpr uint32_t minTapMs = 100;  // shorter contacts are noise, not a finger
  static constexpr uint32_t maxTapMs = 550;  // slow drifts without hold are not taps
  float idle = 0;
  uint32_t raw = 0, recentLow = 0;
  bool pressed = false;
  uint32_t downAt = 0;
  uint32_t taps = 0, holds = 0;

  float drop(uint8_t sensitivity) const {
    // Low, normal and high sensitivity: 9%, 5% and 3% below idle.
    const float delta = idle * (sensitivity == 0 ? 0.09f : sensitivity == 2 ? 0.03f : 0.05f);
    return delta < 8 ? 8 : delta;
  }

  Event sample(uint32_t value, uint32_t now, uint8_t sensitivity) {
    if (!value) return None; // driver error, not a press
    if (raw && now-lastValid > 250) {
      // A gap must neither complete a gesture nor repeat a latched hold.
      if (pressed) held = true;
      contact = pressed;
      changed = now;
    }
    if (!recentLow || value<=recentLow || now-lowAt>2000) {
      recentLow=value;
      lowAt=now;
    }
    raw = value;
    lastValid = now;
    if (!idle) idle = float(value);
    const bool down = value < idle - drop(sensitivity) * (contact ? 0.5f : 1.0f);
    if (down != contact) {
      contact = down;
      changed = now;
    }
    if (!contact && !pressed) {
      // Reacquire quickly if the top was covered during startup.
      idle += (value-idle) * (value > idle ? 0.04f : 0.005f);
    }
    if (pressed != contact && now-changed >= debounceMs) {
      pressed = contact;
      if (pressed) {
        downAt = changed;
        held = false;
      } else if (!held) {
        if (changed-downAt >= holdMs) { ++holds; return Hold; }
        if (changed-downAt < minTapMs || changed-downAt > maxTapMs) return None;
        ++taps;
        return Tap;
      }
    }
    if (pressed && contact && !held && now-downAt >= holdMs) {
      held = true;
      ++holds;
      return Hold;
    }
    return None;
  }

private:
  uint32_t changed = 0, lastValid = 0, lowAt = 0;
  bool contact = false, held = false;
};
