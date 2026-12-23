#pragma once
#include <stdint.h>

// Pure policy, also exercised by the host-side tests. Short power cycles are
// a physical recovery gesture, not evidence of a faulty application.
namespace BootPolicy {
constexpr uint32_t SHORT_MS = 12000;
constexpr uint32_t HEALTHY_MS = 60000;
constexpr uint8_t LIMIT = 3;

struct Record {
  uint32_t image;
  uint8_t crashes;
  uint8_t quickStarts;
  uint8_t unproven;
  uint8_t rollbackTried;
};
enum class Action { Normal, Pair, Restore, Rescue };

inline Action begin(Record &r, uint32_t image, bool powerOn, bool fault) {
  const bool sameImage = r.image == image;
  if (!sameImage || !r.unproven || !fault) r.crashes = 0;
  else if (r.crashes < LIMIT) ++r.crashes;
  if (!powerOn || !sameImage) r.quickStarts = 0;
  if (powerOn) ++r.quickStarts;
  r.image = image;
  r.unproven = 1;
  if (r.quickStarts >= LIMIT) {
    r.quickStarts = 0;
    return Action::Pair;
  }
  if (r.crashes >= LIMIT) return r.rollbackTried ? Action::Rescue : Action::Restore;
  return Action::Normal;
}

inline bool advance(Record &r, uint32_t elapsed, uint32_t serving) {
  if (serving >= HEALTHY_MS && r.unproven) {
    r = {r.image,0,0,0,0};
    return true;
  }
  if (elapsed >= SHORT_MS && r.quickStarts) {
    r.quickStarts = 0;
    return true;
  }
  return false;
}
} // namespace BootPolicy
