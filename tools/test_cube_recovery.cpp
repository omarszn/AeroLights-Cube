#include <cassert>
#include "../AeroCube/BootPolicy.h"
#include "../AeroCube/ImageHeader.h"

using namespace BootPolicy;

int main() {
  Record r{};
  constexpr uint32_t first = 17, other = 23;
  auto power = [&]() { return begin(r, first, true, false); };
  auto crash = [&](uint32_t image) { return begin(r, image, false, true); };

  assert(power() == Action::Normal);
  assert(!advance(r, SHORT_MS - 1, 0));
  assert(power() == Action::Normal);
  assert(advance(r, SHORT_MS, 0)); // Waiting for Wi-Fi is not a healthy boot.
  assert(r.quickStarts == 0 && r.unproven);
  assert(power() == Action::Normal);
  assert(power() == Action::Normal);
  assert(power() == Action::Pair);
  assert(!r.quickStarts && !r.crashes);

  assert(begin(r, first, false, false) == Action::Normal);
  assert(crash(first) == Action::Normal);
  assert(crash(first) == Action::Normal);
  assert(begin(r, first, false, false) == Action::Normal); // Intentional restart
  assert(!r.crashes);
  assert(crash(first) == Action::Normal);
  assert(crash(first) == Action::Normal);
  assert(crash(first) == Action::Restore);
  r.rollbackTried = 1;
  assert(crash(first) == Action::Rescue);
  assert(crash(other) == Action::Normal);
  assert(!r.crashes);
  assert(crash(other) == Action::Normal);
  assert(crash(other) == Action::Normal);
  assert(crash(other) == Action::Rescue); // Never bounce between two broken images.
  assert(!advance(r, HEALTHY_MS + 10000, HEALTHY_MS - 1));
  assert(advance(r, HEALTHY_MS + 10001, HEALTHY_MS));
  assert(!advance(r, HEALTHY_MS + 10002, HEALTHY_MS + 1));
  assert(!r.unproven && !r.crashes && !r.rollbackTried);
  assert(crash(other) == Action::Normal && !r.crashes);

  uint8_t app[36] = {0xe9, 5};
  assert(!cubeImageHeader(app, sizeof app)); // missing descriptor
  app[32] = 0x32; app[33] = 0x54; app[34] = 0xcd; app[35] = 0xab;
  assert(!cubeImageHeader(app, 35));
  assert(cubeImageHeader(app, sizeof app));
  app[12] = 9; // ESP32-S3
  assert(!cubeImageHeader(app, sizeof app));
  app[12] = 0;
  app[0] = 0;
  assert(!cubeImageHeader(app, sizeof app));
}
