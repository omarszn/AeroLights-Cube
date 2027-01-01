#pragma once
#include <tuple>
#include "Instruments.h"
using Instrument::label;

// Only the Arduino loop owns the SPI bus, including all OTA progress frames.
constexpr uint16_t WHITE = TFT_WHITE, CYAN = TFT_CYAN, GREEN = TFT_GREEN;
constexpr uint16_t PINK = TFT_MAGENTA, AMBER = 0xFE40, DIM = 0x8CF6;
constexpr uint16_t PANEL = 0x2108, GRID = 0x0326;

void text(const String &s, int x, int y, uint16_t color, int font = 2, int datum = TL_DATUM) {
  gfx.setTextDatum(datum);
  gfx.setTextColor(color);
  gfx.drawString(s, x, y, font);
  // Transparent overstrike thickens the 16 px face without scaling its spacing.
  if (font == 2 || font == 4) gfx.drawString(s, x+1, y, font);
}
void center(const String &s, int y, uint16_t color, int font = 2) {
  text(s, 120, y, color, font, MC_DATUM);
}
// 20 px digits: larger than the small face, smaller than the old 26 px face.
int figureWidth(const String &s) {
  int w = 0;
  for (unsigned i = 0; i < s.length(); ++i) {
    const char c = s[i];
    w += c == '.' ? 8 : c == '/' ? 10 : Smooth::textWidth(Smooth::large, String(c));
  }
  return w;
}
void figure(const String &s, int x, int y, uint16_t color, int datum = TL_DATUM) {
  const int w = figureWidth(s);
  if (datum == TR_DATUM) x -= w;
  else if (datum == MC_DATUM) x -= w / 2;
  const int cy = y + Smooth::large.cap / 2;
  for (unsigned i = 0; i < s.length(); ++i) {
    const char c = s[i];
    if (c == '.') {
      gfx.fillRect(x + 2, y + Smooth::large.cap - 3, 3, 3, color);
      x += 8;
    } else if (c == '/') {
      gfx.drawLine(x + 1, y + Smooth::large.cap - 1, x + 8, y + 1, color);
      gfx.drawLine(x + 2, y + Smooth::large.cap - 1, x + 9, y + 1, color);
      x += 10;
    } else {
      const String glyph(c);
      Smooth::draw(Smooth::large, glyph, x, cy, color);
      x += Smooth::textWidth(Smooth::large, glyph);
    }
  }
}
void showMessage(const String &title, const String &subtitle) {
  if (!displayReady) return;
  FrameGuard guard;
  compose([&] {
    frame.fillSprite(TFT_BLACK);
    center(title, 92, WHITE, 4);
    center(subtitle, 134, CYAN);
  });
}
void showNetwork(const String &name, const String &ip, bool portal) {
  if (!displayReady) return;
  FrameGuard guard;
  compose([&] {
    frame.fillSprite(TFT_BLACK);
    center(portal ? "WI-FI SETUP" : "AEROCUBE   /   ONLINE", 28, portal ? AMBER : GREEN);
    center(name, 69, WHITE, 4);
    center(portal ? "Join hotspot  /  password" : "Maintenance  /  admin key", 101, DIM);
    center(deviceKey, 128, CYAN, deviceKey.length() > 8 ? 2 : 4);
    gfx.drawFastHLine(18, 158, 204, PANEL);
    center("http://" + ip + "/", 186, WHITE);
    center(portal ? "SELECT A 2.4 GHz NETWORK" : "POWER CYCLE TO VIEW KEY AGAIN", 218, DIM, 1);
  });
}
void showUpdate(const String &source, int percent) {
  if (!displayReady) return;
  FrameGuard guard;
  compose([&] {
    frame.fillSprite(TFT_BLACK);
    center(source, 64, CYAN, 4);
    center(String(percent) + "%", 108, WHITE, 4);
    gfx.drawRect(19, 140, 202, 10, DIM);
    gfx.fillRect(20, 141, percent * 2, 8, GREEN);
    center("DO NOT POWER OFF", 182, AMBER);
  });
}

String bearing(float value) {
  char buf[5];
  snprintf(buf, sizeof(buf), "%03d", int(lroundf(value)) % 360);
  return buf;
}
int arcX(float degrees, int radius) { return 120 + lroundf(sinf(radians(degrees)) * radius); }
int arcY(float degrees, int radius) { return 180 - lroundf(cosf(radians(degrees)) * radius); }
void spoke(float a, int inner, int outer, uint16_t color) {
  gfx.drawLine(arcX(a, inner), arcY(a, inner), arcX(a, outer), arcY(a, outer), color);
}
// Local 24-hour HH:MM from the frame's timestamp, "--:--" until NTP has synced.
String localClock() {
  if (!timeReady()) return "--:--";
  const time_t local = frameTime+lroundf(cfg.tz*3600);
  struct tm t;
  gmtime_r(&local,&t);
  char hm[6];
  snprintf(hm,sizeof(hm),"%02d:%02d",t.tm_hour,t.tm_min);
  return hm;
}
// Flight plan legs inside the zoom area: the active leg magenta, later legs
// white, each fix with a small diamond and its name. Kept above the bottom strip.
void drawRoute(const Flight &data, int range) {
  const float scale = float(NavScale::arcRadius) / range / 10;  // pixels per 0.1 NM
  auto px = [&](int i) { return 120 + data.routeX[i]*scale; };
  auto py = [&](int i) { return 180 - data.routeY[i]*scale; };
  for (int i = 0; i+1 < data.routeCount; ++i) {
    float ax=px(i), ay=py(i), bx=px(i+1), by=py(i+1);
    if (!NavScale::clip(ax,ay,bx,by,0,0,239,200)) continue;
    const uint16_t ink = i == 0 ? PINK : WHITE;
    const int ox = fabsf(bx-ax) < fabsf(by-ay), oy = !ox;  // two pixels wide
    gfx.drawLine(lroundf(ax),lroundf(ay),lroundf(bx),lroundf(by),ink);
    gfx.drawLine(lroundf(ax)+ox,lroundf(ay)+oy,lroundf(bx)+ox,lroundf(by)+oy,ink);
  }
  int boxes[Flight::maxRoute][4], drawn = 0;  // name boxes, so close fixes never overprint
  for (int i = 1; i < data.routeCount; ++i) {
    const float x=px(i), y=py(i);
    if (x < 4 || x > 235 || y < 4 || y > 196) continue;
    const int cx=lroundf(x), cy=lroundf(y);
    const uint16_t ink = i == 1 ? PINK : WHITE;
    gfx.drawLine(cx,cy-5,cx+5,cy,ink); gfx.drawLine(cx+5,cy,cx,cy+5,ink);
    gfx.drawLine(cx,cy+5,cx-5,cy,ink); gfx.drawLine(cx-5,cy,cx,cy-5,ink);
    const bool left = cx > 180;
    const int w = 8*strlen(data.routeName[i])+1, l = left ? cx-8-w : cx+8, t = cy-8;
    bool clear = true;
    for (int b = 0; b < drawn; ++b)
      if (l < boxes[b][2] && boxes[b][0] < l+w && t < boxes[b][3] && boxes[b][1] < t+16) clear = false;
    if (!clear) continue;
    boxes[drawn][0]=l; boxes[drawn][1]=t; boxes[drawn][2]=l+w; boxes[drawn][3]=t+16; ++drawn;
    text(data.routeName[i],l,t,ink);
  }
}

void drawND(const Flight &data, bool on) {
  constexpr int outer=NavScale::arcRadius;
  bool route = on && data.waypoint[0];
  const bool plan = on && data.routeCount >= 2;
  float hdg = on ? data.heading : 0;
  const int viewRange = ndViewRange(data, on);
  drawNdSurface(data, on, viewRange);
  for (int a = -90; a < 90; ++a) {
    for (int r : {outer/2, outer})
      gfx.drawLine(arcX(a,r), arcY(a,r), arcX(a+1,r), arcY(a+1,r), r == outer ? WHITE : GRID);
  }
  if (on) {
    float selected = remainderf(data.selected - hdg, 360);
    for (int r = 16; r < outer-5; r += 10) spoke(selected, r, r + 5, CYAN);
    // Pin an off-scale bug to the appropriate edge, not the opposite bearing.
    float bug = constrain(selected, -50.f, 50.f);
    for (int side : {-1, 1}) {
      float edge = bug + side * 3;
      gfx.drawLine(arcX(bug,outer), arcY(bug,outer), arcX(edge,outer+7), arcY(edge,outer+7), CYAN);
      spoke(edge, outer-4, outer+7, CYAN);
    }
    if (plan) drawRoute(data, viewRange);
    else if (route) {
      float a = remainderf(data.track - hdg, 360);
      // The bridge supplies distance and desired track, not a geographic
      // waypoint bearing. Show remaining leg length along the DTK line.
      int leg=NavScale::distancePixels(data.distance,viewRange);
      int end=leg<0 ? outer : leg;
      spoke(a, 0, end, PINK);
      gfx.drawLine(121,180,arcX(a,end)+1,arcY(a,end),PINK);
      if (leg>=14 && fabsf(a)<=90) {
        int x=arcX(a,leg), y=arcY(a,leg);
        gfx.drawLine(x,y-5,x+5,y,PINK);
        gfx.drawLine(x+5,y,x,y+5,PINK);
        gfx.drawLine(x,y+5,x-5,y,PINK);
        gfx.drawLine(x-5,y,x,y-5,PINK);
      }
    }
    for (int b = 0; b < 360; b += 10) {
      float a = remainderf(b - hdg, 360);
      if (fabsf(a) > 60) continue;
      spoke(a, outer-(b%30 ? 7 : 11), outer, WHITE);
      if (b % 30 == 0) {
        label(String(b / 10),arcX(a,outer-24),arcY(a,outer-24),WHITE,MC_DATUM);
      }
    }
  }
  figure(localClock(), 12, 14, WHITE);
  gfx.drawRect(93,11,54,29,WHITE);
  figure(on ? bearing(hdg) : String("---"), 120, 15, WHITE, MC_DATUM);
  gfx.fillTriangle(116,40,124,40,120,46,WHITE);
  // Fuel on board as a share of total tank capacity; amber below 15%.
  const bool fuel = on && data.fuel >= 0;
  const String percent = fuel ? String(data.fuel)+"%" : String("---");
  label(percent,228,13,fuel && data.fuel < 15 ? AMBER : WHITE,TR_DATUM);
  text("FUEL",224-Instrument::width(percent),12,CYAN,2,TR_DATUM);
  label(String(viewRange)+" NM",228,33,GREEN,TR_DATUM);
  // Waypoint, ground speed and altitude share the bottom rows.
  const bool warn = on && data.fuelShort;
  const bool flash = warn && (frameMs / 400) % 2;
  if (warn) gfx.drawRect(8, 136, 96, 48, flash ? AMBER : GRID);
  const uint16_t ink = warn ? (flash ? AMBER : WHITE) : GREEN;
  char power[12] = "---";
  if (on && data.power >= 0)
    snprintf(power, sizeof(power), data.n1 ? "N1 %d%%" : "PWR %d%%", data.power);
  text(power, 12, 140, ink, 2);
  char reach[16] = "---/---";
  if (on && data.rangeNm >= 0 && data.leftNm >= 0)
    snprintf(reach, sizeof(reach), "%d/%d", data.rangeNm, data.leftNm);
  figure(reach, 12, 158, warn ? ink : WHITE);
  label(viewRange==1 ? String("0.5") : viewRange==5 ? String("2.5") : String(viewRange/2),202,134,GREEN,MC_DATUM);
  label("ALT FT",228,192,CYAN,TR_DATUM);
  figure(on ? String(data.altitude) : String("-----"), 227, 206, WHITE, TR_DATUM);
  if (!on) label("WAITING FOR MSFS",120,88,AMBER,MC_DATUM);
  // Lift the aircraft so ground speed can sit between the waypoint and altitude.
  gfx.fillTriangle(120,156,117,185,123,185,WHITE);
  gfx.fillTriangle(120,167,103,177,137,177,WHITE);
  gfx.fillTriangle(120,180,113,186,127,186,WHITE);
  label("GS KT",120,192,CYAN,MC_DATUM);
  const String gs = on ? String(data.speed) : String("---");
  figure(gs, 120, 206, WHITE, MC_DATUM);
  if (route) {
    String waypoint=data.waypoint;
    if (waypoint.length()>7) text(waypoint,12,190,PINK,2);
    else label(waypoint,12,188,PINK);
    figure(String(data.distance,data.distance<100?1:0), 12, 206, WHITE);
  }
}

// Edge-to-edge scope: the map fills the panel and the beam sweeps to the
// screen edge. Half the panel width is the selected ADS-B range. The sweep
// only depends on the clock, never on traffic or network data.
constexpr int scopeHalf = 120;
constexpr uint32_t sweepMs = 4000;
inline int scopeX(float east) { return 120 + int(lroundf(east * scopeHalf)); }
inline int scopeY(float south) { return 120 + int(lroundf(south * scopeHalf)); }
// Radar colour themes. Every scope element is a brightness level 0-7 of the
// selected colour, so the map, beam, rings and labels always match.
constexpr uint8_t RADAR_THEMES = 4;
constexpr uint8_t themeRgb[RADAR_THEMES][3] = {{0,255,0},{255,170,0},{0,220,255},{230,236,255}};
uint16_t scopeInk(int level) {
  const uint8_t *c = themeRgb[cfg.radarColor < RADAR_THEMES ? cfg.radarColor : 0];
  const int r=c[0]*level/7, g=c[1]*level/7, b=c[2]*level/7;
  return uint16_t((r&0xF8)<<8 | (g&0xFC)<<3 | b>>3);
}
// Beam line: the theme colour lifted halfway to white.
uint16_t scopeBeam() {
  const uint8_t *c = themeRgb[cfg.radarColor < RADAR_THEMES ? cfg.radarColor : 0];
  const int r=(c[0]+255)/2, g=(c[1]+255)/2, b=(c[2]+255)/2;
  return uint16_t((r&0xF8)<<8 | (g&0xFC)<<3 | b>>3);
}
void sweepScope(float angle) {
  // Pixels are written straight into the band: RGB565 words stored high byte
  // first, as the sprite keeps them.
  static uint16_t ink[8];
  static int8_t inkTheme = -1;
  if (inkTheme != cfg.radarColor) {
    for (int level=0; level<8; level++) {
      const uint16_t c = scopeInk(level);
      ink[level] = uint16_t(c<<8 | c>>8);
    }
    inkTheme = cfg.radarColor;
  }
  uint16_t *pixels = static_cast<uint16_t *>(frame.getPointer());
  const int firstRow = max(gfx.top,gfx.clipTop), lastRow = min(gfx.top+BAND_ROWS,gfx.clipBottom);
  // The loop task can replace the map between frames; read the pointer once.
  const uint8_t *map = mapPixels;
  const int sx = lroundf(256*sinf(angle)), sy = -lroundf(256*cosf(angle));
  static const uint8_t bright[] = {0,1,2,3}, dim[] = {0,0,1,1};
  const uint8_t *tones = cfg.mapDim ? dim : bright;
  static uint8_t coord[240];
  static bool ready = false;
  if (!ready) {
    for (int i=0;i<240;i++) coord[i] = uint8_t(i*200/240);
    ready = true;
  }
  for (int y=firstRow-120; y<lastRow-120; ++y) {
    const int row = coord[y+120]*200;
    uint16_t *dest = pixels + (y+120-gfx.top)*240;
    for (int x=-120; x<120; ++x) {
      int level = 0;
      if (map) {
        const int p = row + coord[x+120];
        level = tones[(map[p/4]>>((p%4)*2))&3];
      }
      const int along=x*sx+y*sy, behind=x*sy-y*sx;
      if (along>0 && behind>=0 && behind<along*2) {
        // Ordered dithering softens the trailing edge of the beam.
        const int fade=16-(behind*8/along);
        level += (fade+((x&1)*2+(y&1)))/4;
      }
      if (level > 7) level = 7;
      *dest++ = ink[level];
    }
  }
  for (int a=0;a<360;a+=6) {  // dashed half-range ring
    float r0=radians(a), r1=radians(a+3);
    gfx.drawLine(120+lroundf(60*sinf(r0)),120-lroundf(60*cosf(r0)),
                   120+lroundf(60*sinf(r1)),120-lroundf(60*cosf(r1)),scopeInk(3));
  }
  gfx.drawLine(120,120,120+sx*170/256,120+sy*170/256,scopeBeam());
}

// Black data-block backing, as on an ATC display, keeps text legible on the map.
void dataBlock(const String &s, int x, int y, uint16_t color, int datum = TL_DATUM) {
  const int w = Instrument::width(s);
  const int left = datum==TR_DATUM ? x-w : datum==MC_DATUM ? x-w/2 : x;
  gfx.fillRect(left-3,y-3,w+6,20,TFT_BLACK);
  label(s,left,y,color);
}

// Airliner silhouette, nose up, in pixels about the aircraft position.
constexpr int8_t planeShape[][6] = {
  {0,-8,-1,-5,1,-5},                         // nose
  {-1,-5,1,-5,1,6}, {-1,-5,1,6,-1,6},        // fuselage
  {0,-3,-8,2,0,1}, {0,-3,8,2,0,1},           // wings
  {0,3,-4,7,0,6}, {0,3,4,7,0,6},             // tailplane
};
void airplane(int cx, int cy, float course, float scale, uint16_t color) {
  const float s=sinf(radians(course))*scale, c=cosf(radians(course))*scale;
  for (auto &t : planeShape) {
    int p[6];
    for (int k=0;k<6;k+=2) {
      p[k]   = cx+lroundf(t[k]*c - t[k+1]*s);
      p[k+1] = cy+lroundf(t[k]*s + t[k+1]*c);
    }
    gfx.fillTriangle(p[0],p[1],p[2],p[3],p[4],p[5],color);
  }
}

void drawRadar() {
  bool fresh = radarTime && millis()-radarTime < 20000;
  sweepScope((frameMs%sweepMs)*(6.28318531f/sweepMs));
  for (auto [c,x,y] : {std::tuple<const char*,int,int>{"N",120,22},{"E",218,120},{"S",120,218},{"W",22,120}}) {
    gfx.fillRect(x-7,y-9,14,18,TFT_BLACK);
    label(c,x,y,WHITE,MC_DATUM);
  }
  label(cfg.radius==1 ? String("0.5") : String(cfg.radius/2),164,166,scopeInk(6));
  gfx.drawCircle(120,120,4,CYAN);
  gfx.drawLine(112,120,116,120,CYAN);
  gfx.drawLine(124,120,128,120,CYAN);
  gfx.drawLine(120,112,120,116,CYAN);
  gfx.drawLine(120,124,120,128,CYAN);
  dataBlock(localClock(),15,15,scopeInk(7));
  dataBlock(String(cfg.radius)+"NM",225,15,WHITE,TR_DATUM);
  if (!mapPixels) dataBlock("NO MAP",15,211,DIM);
  dataBlock(fresh ? String(radar.count)+" AC" : String("NO FEED"),225,211,fresh?scopeInk(7):AMBER,TR_DATUM);
  if (!fresh || !radar.count) {
    dataBlock(!timeReady() ? "SYNCING TIME" : fresh ? "NO TRAFFIC" : "AWAITING ADS-B",120,84,WHITE,MC_DATUM);
    return;
  }
  // Labels are nearest-first. Try left/right/above/below; avoid corner/cardinal blocks and targets.
  constexpr int keepOut[][4] = {{12,12,80,32},{110,12,130,32},{156,12,228,32},{12,110,32,130},{208,110,228,130},{110,204,130,228},{150,204,228,228}};
  const int count = min(radar.count,48);
  int x[48],y[48],lx[4],ly[4],lw[4],labels=0;
  for (int i=0;i<count;i++) {
    x[i]=scopeX(radar.aircraft[i].x);
    y[i]=scopeY(radar.aircraft[i].y);
  }
  for (int i=0;i<count && labels<4;i++) {
    const Target &p=radar.aircraft[i];
    char fl[12];
    snprintf(fl,sizeof(fl),"FL%03d",int(roundf(p.altitude/100.f)));
    const String level = p.altitude<0 ? String("FL---") : String(fl);
    int w=max(Instrument::width(p.id),Instrument::width(level))+8;
    const int pos[][4] = {
      {x[i]+10, constrain(y[i]-17,14,192), x[i]+10, 0},
      {x[i]-10-w, constrain(y[i]-17,14,192), x[i]-11, 0},
      {constrain(x[i]-w/2,12,228-w), y[i]-44, 0, y[i]-11},
      {constrain(x[i]-w/2,12,228-w), y[i]+10, 0, y[i]+10},
    };
    bool placed = false;
    for (int pass=0; pass<2 && !placed; pass++) {
      for (int k=0;k<4;k++) {
        int l=pos[k][0], t=pos[k][1];
        if (l<12 || l+w>228 || t<14 || t+34>226 || (l<128 && l+w>112 && t<128 && t+34>112)) continue;
        bool clear=true;
        for (auto &ko : keepOut) if (l<ko[2] && l+w>ko[0] && t<ko[3] && t+34>ko[1]) clear=false;
        for (int j=0;j<labels;j++)
          if (l<lx[j]+lw[j]+2 && l+w+2>lx[j] && abs(ly[j]-t)<36) clear=false;
        if (pass==0) {
          for (int j=0;j<count;j++)
            if (j!=i && x[j]>l-5 && x[j]<l+w+5 && y[j]>t-5 && y[j]<t+39) clear=false;
        }
        if (!clear) continue;
        lx[labels]=l; ly[labels]=t; lw[labels++]=w;
        int ax = k<2 ? pos[k][2] : constrain(x[i],l+4,l+w-5);
        int ay = k<2 ? t+17 : pos[k][3];
        gfx.drawLine(x[i],y[i],ax,ay,scopeInk(7));
        gfx.fillRect(l,t,w,34,TFT_BLACK);
        gfx.drawRect(l,t,w,34,scopeInk(3));
        label(p.id,l+4,t+3,WHITE);
        label(level,l+4,t+18,scopeInk(7));
        placed = true;
        break;
      }
    }
  }
  for (int i=count-1;i>=0;i--) {
    const Target &p=radar.aircraft[i];
    if (p.course<0) {
      gfx.fillRect(x[i]-3,y[i]-3,7,7,TFT_BLACK);
      gfx.fillRect(x[i]-2,y[i]-2,5,5,scopeInk(7));
    } else {
      airplane(x[i],y[i],p.course,1.35f,TFT_BLACK);
      airplane(x[i],y[i],p.course,1.f,scopeInk(7));
    }
    gfx.fillRect(x[i],y[i],1,1,WHITE);
  }
}

// Square aviator dial. Angles are clockwise from twelve. A point at
// "radius" r lies on the square of half-size r, not on a circle. Everything is
// drawn anti-aliased on an RGB565 sprite (or at reduced precision on RGB332).
constexpr uint16_t ORANGE = 0xFD20, BLUE = 0x34DF, RED = 0xF8A2, FACE = 0x10A2;
void squarePoint(float degrees, float half, float &x, float &y) {
  const float s=sinf(radians(degrees)), c=-cosf(radians(degrees));
  const float m=fmaxf(fabsf(s),fabsf(c));
  x=120+s/m*half;
  y=120+c/m*half;
}
void dialPoint(float degrees, float r, float cx, float cy, float &x, float &y) {
  x=cx+sinf(radians(degrees))*r;
  y=cy-cosf(radians(degrees))*r;
}
void stroke(float x0, float y0, float x1, float y1, float width, uint16_t color) {
  gfx.drawWideLine(x0,y0,x1,y1,width,color);
}
// Filled triangle with smoothed edges.
void polygon(float x0, float y0, float x1, float y1, float x2, float y2, uint16_t color) {
  gfx.fillTriangle(lroundf(x0),lroundf(y0),lroundf(x1),lroundf(y1),lroundf(x2),lroundf(y2),color);
  stroke(x0,y0,x1,y1,1.2f,color);
  stroke(x1,y1,x2,y2,1.2f,color);
  stroke(x2,y2,x0,y0,1.2f,color);
}
void pointer(float degrees, float tip, float base, float spread, float cx, float cy, uint16_t color) {
  float x0,y0,x1,y1,x2,y2;
  dialPoint(degrees,tip,cx,cy,x0,y0);
  dialPoint(degrees-spread,base,cx,cy,x1,y1);
  dialPoint(degrees+spread,base,cx,cy,x2,y2);
  polygon(x0,y0,x1,y1,x2,y2,color);
}
// Tapered sword hand with a dark edge so it stays legible over the readouts.
void hand(float degrees, float length, float baseRadius, float tipRadius, uint16_t color) {
  const float x=sinf(radians(degrees)), y=-cosf(radians(degrees));
  gfx.drawWedgeLine(120-x*8,120-y*8,120+x*length,120+y*length,baseRadius+1.6f,tipRadius+1.6f,TFT_BLACK);
  gfx.drawWedgeLine(120-x*8,120-y*8,120+x*length,120+y*length,baseRadius,tipRadius,color);
}
void subdial(int cx, int cy, int r) {
  gfx.fillSmoothCircle(cx,cy,r,DIM,TFT_BLACK);
  gfx.fillSmoothCircle(cx,cy,r-1,FACE,DIM);
}
void drawAviator() {
  using namespace Instrument;
  using Smooth::Align;
  time_t now=frameTime,local=now+lroundf(cfg.tz*3600);
  struct tm z,t;
  gmtime_r(&now,&z);
  gmtime_r(&local,&t);
  const bool synced=timeReady();
  const bool wx = weatherTime && millis()-weatherTime < 1800000;
  float x0,y0,x1,y1,x2,y2;

  // Minute track and 24-hour GMT bezel follow the square panel.
  for (int i=0;i<60;i++) {
    squarePoint(i*6,i%5 ? 103 : 99,x0,y0);
    squarePoint(i*6,107,x1,y1);
    stroke(x0,y0,x1,y1,i%5 ? 1.0f : 2.2f,i%5 ? DIM : WHITE);
  }
  for (int h=2;h<24;h+=2) {
    squarePoint(h*15,86,x0,y0);
    char n[4];
    snprintf(n,sizeof(n),"%02d",h);
    Smooth::draw(Smooth::tiny,n,lroundf(x0),lroundf(y0),WHITE,Align::Center);
  }
  // Aircraft at 24.
  stroke(120,19,120,38,3.6f,WHITE);
  gfx.drawWedgeLine(120,28,106,34,2.4f,0.8f,WHITE);
  gfx.drawWedgeLine(120,28,134,34,2.4f,0.8f,WHITE);
  gfx.drawWedgeLine(120,36,113,39,1.6f,0.7f,WHITE);
  gfx.drawWedgeLine(120,36,127,39,1.6f,0.7f,WHITE);
  if (synced) {  // GMT pointer on the 24-hour scale
    const float gmt=(z.tm_hour+z.tm_min/60.f)*15;
    squarePoint(gmt,98,x0,y0);
    squarePoint(gmt-3.5f,108,x1,y1);
    squarePoint(gmt+3.5f,108,x2,y2);
    polygon(x0,y0,x1,y1,x2,y2,ORANGE);
  }

  // Sky condition, oktas from the METAR or Open-Meteo cloud cover.
  subdial(120,64,19);
  for (int o=0;o<=8;o++) {
    dialPoint(-120+o*30,14,120,64,x0,y0);
    dialPoint(-120+o*30,18,120,64,x1,y1);
    stroke(x0,y0,x1,y1,1.6f,wx && weather.oktas>=o ? CYAN : GRID);
  }
  if (wx && weather.oktas==0) gfx.fillSmoothCircle(120,64,7,AMBER,FACE);
  else {
    const uint16_t cloud = wx && weather.oktas>=0 ? WHITE : DIM;
    gfx.fillSmoothCircle(114,67,4,cloud,FACE);
    gfx.fillSmoothCircle(120,62,6,cloud,FACE);
    gfx.fillSmoothCircle(126,67,4,cloud,FACE);
    gfx.fillRect(114,67,13,5,cloud);
  }
  Smooth::draw(Smooth::mid,wx ? "Q"+String(weather.pressure,0) : String("Q----"),120,95,CYAN,Align::Center);

  // Wind: the arrow points to where the wind comes from.
  subdial(68,124,22);
  for (int a=0;a<360;a+=90) {
    dialPoint(a,17,68,124,x0,y0);
    dialPoint(a,21,68,124,x1,y1);
    stroke(x0,y0,x1,y1,1.6f,WHITE);
  }
  pointer(0,21,16,10,68,124,ORANGE);
  if (wx && weather.direction>=0) pointer(weather.direction,21,12,18,68,124,CYAN);
  Smooth::draw(Smooth::mid,wx ? String(weather.wind) : String("--"),68,119,WHITE,Align::Center);
  Smooth::draw(Smooth::tiny,"KT",68,133,DIM,Align::Center);

  // Temperature arc, -10 to 50 C, cold to hot.
  subdial(172,124,22);
  for (int i=0;i<=12;i++) {
    const float a=-135+i*22.5f;
    dialPoint(a,16,172,124,x0,y0);
    dialPoint(a,20,172,124,x1,y1);
    stroke(x0,y0,x1,y1,1.8f,i<3 ? BLUE : i<7 ? GREEN : i<10 ? AMBER : RED);
  }
  if (wx) pointer(-135+(constrain(weather.temp,-10.f,50.f)+10)*4.5f,23,15,7,172,124,WHITE);
  Smooth::draw(Smooth::mid,wx ? String(weather.temp,0)+"`" : String("--"),172,119,WHITE,Align::Center);
  Smooth::draw(Smooth::tiny,wx ? String(weather.humidity,0)+"%" : String("RH"),172,133,DIM,Align::Center);

  char zulu[8];
  snprintf(zulu,sizeof(zulu),"%02d%02dZ",z.tm_hour,z.tm_min);
  Smooth::draw(Smooth::mid,synced ? zulu : "----Z",120,140,CYAN,Align::Center);

  // Local time with seconds beside it, then the date.
  char clock[8],seconds[4];
  snprintf(clock,sizeof(clock),"%02d:%02d",t.tm_hour,t.tm_min);
  snprintf(seconds,sizeof(seconds),"%02d",t.tm_sec);
  const int span=Smooth::textWidth(Smooth::big,"00:00")+6+Smooth::textWidth(Smooth::tiny,"00");
  const int left=120-span/2;
  Smooth::draw(Smooth::big,synced ? clock : "--:--",left,168,WHITE);
  Smooth::draw(Smooth::tiny,synced ? seconds : "--",left+span,176,0xAD55,Align::Right);
  char day[16];
  strftime(day,sizeof(day),"%a %d %b",&t);
  Smooth::draw(Smooth::mid,synced ? day : "SYNCING",120,191,synced?WHITE:AMBER,Align::Center);

  if (synced) {
    const float minute=t.tm_min+t.tm_sec/60.f, hour=(t.tm_hour%12)*30+minute/2;
    hand(hour,56,3.6f,1.6f,WHITE);
    hand(minute*6,84,2.8f,1.1f,WHITE);
    gfx.fillSmoothCircle(120,120,6,TFT_BLACK);
    gfx.fillSmoothCircle(120,120,3,ORANGE);
  }
}

#include "ClockThemes.h"

// Paints the current band (gfx.top) for the active screen.
void paintScreen(uint8_t app) {
  frame.fillSprite(TFT_BLACK);
  if (app == ND) drawND(flight,live());
  else if (app == RADAR) drawRadar();
  else drawClock();
  if (button.pressed) {
    uint32_t elapsed=frameMs-button.downAt;
    if (elapsed<TouchInput::holdMs) {
      gfx.fillRect(12,229,216,3,PANEL);
      gfx.fillRect(12,229,1+elapsed*215/TouchInput::holdMs,3,CYAN);
    }
  }
}
void drawApp() {
  if (cleaning()) return paintCleaner();
  compose([] { paintScreen(activeApp); });
}
