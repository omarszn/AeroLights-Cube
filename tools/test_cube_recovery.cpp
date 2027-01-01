#include <cassert>
#include <cmath>
#include <initializer_list>
#include "../AeroCube/BootPolicy.h"
#include "../AeroCube/CleanerPlan.h"
#include "../AeroCube/DashboardAccess.h"
#include "../AeroCube/ImageHeader.h"
#include "../AeroCube/NavScale.h"
#include "../AeroCube/TouchInput.h"
struct { float lat,lon; int radius; } cfg{};
#include "../AeroCube/RadarMap.h"

using namespace BootPolicy;

static void testTouch() {
  TouchInput pad;
  uint32_t t=UINT32_MAX-100;
  // 100 Hz trace across millis() rollover. A brief spike and invalid reads
  // must not trigger; a 7% dip is enough at the default sensitivity.
  auto feed=[&](uint32_t raw, int samples, uint8_t sensitivity=1) {
    int events=0;
    for (int i=0;i<samples;i++,t+=10) {
      auto event=pad.sample(raw,t,sensitivity);
      if (event!=TouchInput::None) ++events;
    }
    return events;
  };
  assert(!feed(1626,4) && !feed(1510,1) && !feed(1625,3));
  assert(!feed(1510,5) && pad.pressed && !feed(0,2));
  assert(!feed(1625,2) && !feed(1510,3)); // bounce
  assert(feed(1626,4)==1 && pad.taps==1 && !pad.holds && !pad.pressed);
  assert(pad.recentLow==1510);
  assert(!feed(1510,80));
  assert(feed(1510,1)==1 && pad.holds==1 && pad.pressed);
  assert(!feed(1510,200) && !feed(0,40) && !feed(1510,120));
  assert(!feed(1626,10) && pad.taps==1 && pad.holds==1);
  assert(!feed(1560,10) && !feed(1626,10));
  assert(!feed(1560,12,2) && feed(1626,5,2)==1);
  assert(!feed(1510,12,0) && !feed(1626,10,0));
  assert(!feed(1510,8) && !feed(0,90) && !feed(1626,8));
  assert(!pad.pressed && pad.taps==2 && pad.holds==1);
  assert(!feed(1510,7) && !feed(1626,10) && pad.taps==2); // 70 ms blip is not a tap

  int range=NavScale::defaultNm;
  for (int next : {20,10,5,320,160,80,40}) {
    range=NavScale::step(range,true,true);
    assert(range==next && NavScale::valid(range));
  }
  assert(!NavScale::valid(0) && !NavScale::valid(15) && !NavScale::valid(640));
  assert(NavScale::step(5,true)==5 && NavScale::step(320,false)==320);
  assert(NavScale::distancePixels(10,40)==34 && NavScale::distancePixels(10,20)==67);
  assert(NavScale::distancePixels(10,5)==-1 && NavScale::distancePixels(10,10)==NavScale::arcRadius);
}

void testRouteClip() {
  float ax=120, ay=180, bx=120, by=-5000;  // a leg running far beyond the top edge
  assert(NavScale::clip(ax,ay,bx,by,0,0,239,200));
  assert(ax==120 && ay==180 && bx==120 && by==0);
  ax=-500; ay=100; bx=900; by=100;
  assert(NavScale::clip(ax,ay,bx,by,0,0,239,200) && ax==0 && bx==239 && ay==100 && by==100);
  ax=-50; ay=-50; bx=-10; by=300;                 // entirely left of the screen
  assert(!NavScale::clip(ax,ay,bx,by,0,0,239,200));
  ax=10; ay=210; bx=230; by=230;                  // below the route area
  assert(!NavScale::clip(ax,ay,bx,by,0,0,239,200));
  ax=0; ay=0; bx=300; by=300;                     // diagonal leaving the bottom
  assert(NavScale::clip(ax,ay,bx,by,0,0,239,200) && ax==0 && ay==0 && std::fabs(bx-200)<1e-3 && std::fabs(by-200)<1e-3);
}

int main() {
  testTouch();
  testRouteClip();
  for (auto path : {"/", "/status", "/diagnostics", "/api/diagnostics", "/map.js"})
    assert(!requiresDeviceKey(path, false, false));
  for (auto path : {"/control", "/settings", "/check", "/map", "/cleaner/start", "/cleaner/stop"})
    assert(!requiresDeviceKey(path, true, false));
  assert(requiresDeviceKey("/cleaner/start", true, true) && requiresDeviceKey("/cleaner/stop", false, false));

  // Screen cleaner: 4 s per colour, white only in solid mode, bounded inputs.
  assert(CleanerPlan::colour(CleanerPlan::Cycle, 0) == 0 && CleanerPlan::colour(CleanerPlan::Cycle, 3999) == 0);
  assert(CleanerPlan::colour(CleanerPlan::Cycle, 4000) == 1 && CleanerPlan::colour(CleanerPlan::Cycle, 12000) == 3);
  assert(CleanerPlan::colour(CleanerPlan::Cycle, 16000) == 0 && CleanerPlan::colour(CleanerPlan::White, 9000) == 0);
  assert(CleanerPlan::valid(0, 15, 50) && CleanerPlan::valid(1, 30, 100) && CleanerPlan::valid(0, 0, 10));
  assert(!CleanerPlan::valid(2, 15, 50) && !CleanerPlan::valid(0, 20, 50) && !CleanerPlan::valid(0, 15, 9));
  assert(!CleanerPlan::valid(0, 15, 101) && !CleanerPlan::valid(-1, 15, 50));
  assert(CleanerPlan::remaining(0, 123456) == -1);
  assert(CleanerPlan::remaining(900000, 0) == 900 && CleanerPlan::remaining(900000, 899001) == 1);
  assert(CleanerPlan::remaining(900000, 900000) == 0 && CleanerPlan::remaining(900000, 999999) == 0);
  assert(!requiresDeviceKey("/update", false, false));
  assert(!requiresDeviceKey("/update", true, false));
  assert(!requiresDeviceKey("/install", true, false));
  for (bool hotspot : {false, true}) {
    for (auto path : {"/update", "/fallback", "/install", "/reset", "/rollback", "/recovery", "/screen", "/password", "/unknown"}) {
      if (!hotspot && (path == std::string_view("/update") || path == std::string_view("/install"))) continue;
      assert(requiresDeviceKey(path, false, hotspot));
      assert(requiresDeviceKey(path, true, hotspot));
    }
  }
  assert(requiresDeviceKey("/diagnostics", false, true));
  assert(requiresDeviceKey("/api/diagnostics", false, true));
  assert(!requiresDeviceKey("/scan", false, true));
  assert(!requiresDeviceKey("/join", true, true));
  assert(!requiresDeviceKey("/pair", true, true));
  assert(requiresDeviceKey("/join", true, false));
  assert(requiresDeviceKey("/status", true, false));
  assert(requiresDeviceKey("/map", true, true));

  // Device key: 8-20 letters and digits, so it is always a valid WPA2 key.
  assert(validDeviceKey("12345678") && validDeviceKey("Abcdefgh1234567890XY"));
  assert(!validDeviceKey("1234567") && !validDeviceKey("123456789012345678901"));
  assert(!validDeviceKey("1234 5678") && !validDeviceKey("abcdefg!") && !validDeviceKey(""));

  static_assert(sizeof(Atlas::pixels) == 9*10000);
  for (int range : Atlas::ranges) {
    cfg = {Atlas::lat,Atlas::lon,range};
    selectMap();
    assert(mapPixels && zoomRange(true)<=range && zoomRange(false)>=range);
  }
  cfg.radius=40;
  assert(zoomRange(true)==20 && zoomRange(false)==80);
  cfg.lat=10;
  selectMap();
  assert(!mapPixels);
  cfg.radius=12;
  assert(zoomRange(true)==10 && zoomRange(false)==20);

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
