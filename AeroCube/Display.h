#pragma once
#include <tuple>
#include "Instruments.h"
using Instrument::label;

// Only the Arduino loop owns the SPI bus, including all OTA progress frames.
constexpr uint16_t WHITE = TFT_WHITE, CYAN = TFT_CYAN, GREEN = TFT_GREEN;
constexpr uint16_t PINK = TFT_MAGENTA, AMBER = 0xFE40, DIM = 0x8CF6;
constexpr uint16_t PANEL = 0x2108, GRID = 0x0326;
// App whose finished frame is currently in the sprite. Zero for anything else,
// including the startup key screen, which must never be sent to a browser.
uint8_t shownApp = 0;

void text(const String &s, int x, int y, uint16_t color, int font = 2, int datum = TL_DATUM) {
  frame.setTextDatum(datum);
  frame.setTextColor(color);
  frame.drawString(s, x, y, font);
  // Transparent overstrike thickens the 16 px face without scaling its spacing.
  if (font == 2 || font == 4) frame.drawString(s, x+1, y, font);
}
void center(const String &s, int y, uint16_t color, int font = 2) {
  text(s, 120, y, color, font, MC_DATUM);
}
void showMessage(const String &title, const String &subtitle) {
  if (!displayReady) return;
  shownApp = 0;
  frame.fillSprite(TFT_BLACK);
  center(title, 92, WHITE, 4);
  center(subtitle, 134, CYAN);
  frame.pushSprite(0, 0);
}
void showNetwork(const String &name, const String &ip, bool portal) {
  if (!displayReady) return;
  shownApp = 0;
  frame.fillSprite(TFT_BLACK);
  center(portal ? "WI-FI SETUP" : "AEROCUBE   /   ONLINE", 28, portal ? AMBER : GREEN);
  center(name, 69, WHITE, 4);
  center(portal ? "Join hotspot  /  password" : "Maintenance  /  admin key", 101, DIM);
  center(deviceKey, 128, CYAN, deviceKey.length() > 8 ? 2 : 4);
  frame.drawFastHLine(18, 158, 204, PANEL);
  center("http://" + ip + "/", 186, WHITE);
  center(portal ? "SELECT A 2.4 GHz NETWORK" : "POWER CYCLE TO VIEW KEY AGAIN", 218, DIM, 1);
  frame.pushSprite(0, 0);
}
void showUpdate(const String &source, int percent) {
  if (!displayReady) return;
  shownApp = 0;
  frame.fillSprite(TFT_BLACK);
  center(source, 64, CYAN, 4);
  center(String(percent) + "%", 108, WHITE, 4);
  frame.drawRect(19, 140, 202, 10, DIM);
  frame.fillRect(20, 141, percent * 2, 8, GREEN);
  center("DO NOT POWER OFF", 182, AMBER);
  frame.pushSprite(0, 0);
}

String bearing(float value) {
  char buf[5];
  snprintf(buf, sizeof(buf), "%03d", int(lroundf(value)) % 360);
  return buf;
}
int arcX(float degrees, int radius) { return 120 + lroundf(sinf(radians(degrees)) * radius); }
int arcY(float degrees, int radius) { return 180 - lroundf(cosf(radians(degrees)) * radius); }
void spoke(float a, int inner, int outer, uint16_t color) {
  frame.drawLine(arcX(a, inner), arcY(a, inner), arcX(a, outer), arcY(a, outer), color);
}
void drawND(const Flight &data, bool on) {
  constexpr int outer=NavScale::arcRadius;
  bool route = on && data.waypoint[0];
  float hdg = on ? data.heading : 0;
  for (int a = -90; a < 90; ++a) {
    for (int r : {outer/2, outer})
      frame.drawLine(arcX(a,r), arcY(a,r), arcX(a+1,r), arcY(a+1,r), r == outer ? WHITE : GRID);
  }
  if (on) {
    float selected = remainderf(data.selected - hdg, 360);
    for (int r = 16; r < outer-5; r += 10) spoke(selected, r, r + 5, CYAN);
    // Pin an off-scale bug to the appropriate edge, not the opposite bearing.
    float bug = constrain(selected, -50.f, 50.f);
    for (int side : {-1, 1}) {
      float edge = bug + side * 3;
      frame.drawLine(arcX(bug,outer), arcY(bug,outer), arcX(edge,outer+7), arcY(edge,outer+7), CYAN);
      spoke(edge, outer-4, outer+7, CYAN);
    }
    if (route) {
      float a = remainderf(data.track - hdg, 360);
      // The bridge supplies distance and desired track, not a geographic
      // waypoint bearing. Show remaining leg length along the DTK line.
      int leg=NavScale::distancePixels(data.distance,cfg.navRange);
      int end=leg<0 ? outer : leg;
      spoke(a, 0, end, PINK);
      frame.drawLine(121,180,arcX(a,end)+1,arcY(a,end),PINK);
      if (leg>=14 && fabsf(a)<=90) {
        int x=arcX(a,leg), y=arcY(a,leg);
        frame.drawLine(x,y-5,x+5,y,PINK);
        frame.drawLine(x+5,y,x,y+5,PINK);
        frame.drawLine(x,y+5,x-5,y,PINK);
        frame.drawLine(x-5,y,x,y-5,PINK);
      }
    }
    for (int b = 0; b < 360; b += 10) {
      float a = remainderf(b - hdg, 360);
      if (fabsf(a) > 60) continue;
      spoke(a, outer-(b%30 ? 7 : 11), outer, WHITE);
      if (b % 30 == 0) {
        int x=arcX(a,outer-24),y=arcY(a,outer-24);
        frame.fillRect(x-12,y-8,24,16,TFT_BLACK);
        label(String(b / 10),x,y,WHITE,MC_DATUM);
      }
    }
  }
  label("FMS1",12,13,GREEN);
  label("DTK"+(route ? bearing(data.track) : String("---")),12,33,PINK);
  frame.drawRect(93,11,54,29,WHITE);
  center(on ? bearing(hdg) : String("---"),25,WHITE,4);
  frame.fillTriangle(116,40,124,40,120,46,WHITE);
  label("HDG"+(on ? bearing(data.selected) : String("---")),228,13,CYAN,TR_DATUM);
  label(String(cfg.navRange)+" NM",228,33,GREEN,TR_DATUM);
  if (route) {
    String waypoint=data.waypoint;
    frame.fillRect(9,112,96,39,TFT_BLACK);
    if (waypoint.length()>7) text(waypoint,12,113,PINK);
    else label(waypoint,12,114,PINK);
    label(String(data.distance,data.distance<100?1:0)+"NM",12,134,WHITE);
  }
  label(cfg.navRange==5 ? String("2.5") : String(cfg.navRange/2),202,134,GREEN,MC_DATUM);
  frame.fillRect(0,155,92,46,TFT_BLACK);
  frame.fillRect(140,155,100,46,TFT_BLACK);
  label("GS KT",12,157,CYAN);
  text(on ? String(data.speed) : String("---"),12,173,WHITE,4);
  label("ALT FT",228,157,CYAN,TR_DATUM);
  text(on ? String(data.altitude) : String("-----"),227,173,WHITE,4,TR_DATUM);
  if (!on) label("WAITING FOR MSFS",120,88,AMBER,MC_DATUM);
  frame.fillTriangle(120,164,117,193,123,193,WHITE);
  frame.fillTriangle(120,175,103,185,137,185,WHITE);
  frame.fillTriangle(120,188,113,194,127,194,WHITE);
  frame.fillRect(0,201,240,39,TFT_BLACK);
  const char *labels[] = {"NAV","BCN","STRB","TAXI"};
  for (int i = 0; i < 4; ++i) {
    bool lit = on && data.lights[i];
    int x=12+i*55;
    if (lit) frame.fillRect(x,204,51,23,GREEN);
    else frame.drawRect(x,204,51,23,GRID);
    label(labels[i],x+25,215,lit ? TFT_BLACK : DIM,MC_DATUM);
  }
}

// Full-bleed ATC scope: the map fills the safe square, the green circle is
// the selected ADS-B range. One sweep revolution per five-second poll.
constexpr int scopeRadius = 108;
inline int scopeX(float east) { return 120 + int(lroundf(east * scopeRadius)); }
inline int scopeY(float south) { return 120 + int(lroundf(south * scopeRadius)); }
void sweepScope(float angle) {
  uint8_t *pixels = static_cast<uint8_t *>(frame.getPointer());
  const int sx = lroundf(256*sinf(angle)), sy = -lroundf(256*cosf(angle));
  static const uint8_t inside[] = {0,0x04,0x08,0x0c}, outside[] = {0,0,0x04,0x04};
  static uint8_t coord[2*scopeRadius];
  static bool ready = false;
  if (!ready) {
    for (int i=0;i<2*scopeRadius;i++) coord[i] = uint8_t(i*100/scopeRadius);
    ready = true;
  }
  for (int y=-scopeRadius; y<scopeRadius; ++y) {
    const int row = coord[y+scopeRadius]*200;
    uint8_t *dest = pixels + (120+y)*240 + 120-scopeRadius;
    for (int x=-scopeRadius; x<scopeRadius; ++x) {
      const bool within = x*x+y*y < scopeRadius*scopeRadius;
      uint8_t value = within ? 0x04 : 0;
      if (mapPixels) {
        const int p = row + coord[x+scopeRadius];
        const int tone = (mapPixels[p/4]>>((p%4)*2))&3;
        value = within ? inside[tone] : outside[tone];
      }
      if (within) {
        const int along=x*sx+y*sy, behind=x*sy-y*sx;
        if (along>0 && behind>=0 && behind<along*2) {
          // Ordered dithering softens the trailing edge with only 3 green bits.
          const int fade=16-(behind*8/along);
          value += 4*((fade+((x&1)*2+(y&1)))/4);
        }
      }
      *dest++ = value;
    }
  }
  constexpr uint16_t RING = 0x0320, TICK = 0x05E0;
  for (int a=0;a<360;a+=6) {  // dashed half-range ring
    float r0=radians(a), r1=radians(a+3);
    frame.drawLine(120+lroundf(54*sinf(r0)),120-lroundf(54*cosf(r0)),
                   120+lroundf(54*sinf(r1)),120-lroundf(54*cosf(r1)),RING);
  }
  frame.drawCircle(120,120,scopeRadius,GREEN);
  frame.drawCircle(120,120,scopeRadius-1,RING);
  for (int a=0;a<360;a+=10) {
    float r=radians(a), s=sinf(r), c=cosf(r);
    int inner = a%30 ? scopeRadius-5 : scopeRadius-10;
    frame.drawLine(120+lroundf(inner*s),120-lroundf(inner*c),
                   120+lroundf((scopeRadius-1)*s),120-lroundf((scopeRadius-1)*c),a%30?TICK:GREEN);
  }
  frame.drawLine(120,120,120+sx*scopeRadius/256,120+sy*scopeRadius/256,0xAFF5);
}

// Black data-block backing, as on an ATC display, keeps text legible on the map.
void dataBlock(const String &s, int x, int y, uint16_t color, int datum = TL_DATUM) {
  const int w = Instrument::width(s);
  const int left = datum==TR_DATUM ? x-w : datum==MC_DATUM ? x-w/2 : x;
  frame.fillRect(left-3,y-3,w+6,20,TFT_BLACK);
  label(s,left,y,color);
}

void drawRadar() {
  bool fresh = radarTime && millis()-radarTime < 20000;
  sweepScope((millis()%5000)*0.00125663706f);
  for (auto [c,x,y] : {std::tuple<const char*,int,int>{"N",120,20},{"E",220,120},{"S",120,220},{"W",20,120}}) {
    frame.fillRect(x-7,y-9,14,18,TFT_BLACK);
    label(c,x,y,WHITE,MC_DATUM);
  }
  const String half = cfg.radius==1 ? "0.5" : String(cfg.radius/2);
  label(half,159,150,0x05E0);
  frame.drawCircle(120,120,4,CYAN);
  frame.drawLine(112,120,116,120,CYAN);
  frame.drawLine(124,120,128,120,CYAN);
  frame.drawLine(120,112,120,116,CYAN);
  frame.drawLine(120,124,120,128,CYAN);
  dataBlock("ADS-B",15,15,GREEN);
  dataBlock(String(cfg.radius)+"NM",225,15,WHITE,TR_DATUM);
  frame.fillRect(12,206,62,22,TFT_BLACK);
  text(mapPixels ? "(c) OSM" : "NO MAP",15,209,DIM);
  dataBlock(fresh ? String(radar.count)+" AC" : String("NO FEED"),225,211,fresh?GREEN:AMBER,TR_DATUM);
  if (!fresh || !radar.count) {
    dataBlock(!timeReady() ? "SYNCING TIME" : fresh ? "NO TRAFFIC" : "AWAITING ADS-B",120,84,WHITE,MC_DATUM);
    return;
  }
  // Labels are nearest-first. Try both sides; avoid corner blocks and targets.
  constexpr int keepOut[][4] = {{12,12,80,32},{156,12,228,32},{12,204,76,228},{150,204,228,228}};
  int x[48],y[48],lx[4],ly[4],lw[4],labels=0;
  for (int i=0;i<radar.count;i++) {
    x[i]=scopeX(radar.aircraft[i].x);
    y[i]=scopeY(radar.aircraft[i].y);
  }
  for (int i=0;i<radar.count && labels<4;i++) {
    const Target &p=radar.aircraft[i];
    char fl[12];
    snprintf(fl,sizeof(fl),"FL%03d",int(roundf(p.altitude/100.f)));
    const String level = p.altitude<0 ? String("FL---") : String(fl);
    int w=max(Instrument::width(p.id),Instrument::width(level))+8;
    for (int side : {1,-1}) {
      int l=x[i]+(side>0?9:-9-w), t=constrain(y[i]-17,14,194);
      if (l<12 || l+w>228 || (l<128 && l+w>112 && t<128 && t+34>112)) continue;
      bool clear=true;
      for (auto &k : keepOut) if (l<k[2] && l+w>k[0] && t<k[3] && t+34>k[1]) clear=false;
      for (int j=0;j<labels;j++)
        if (l<lx[j]+lw[j]+2 && l+w+2>lx[j] && abs(ly[j]-t)<36) clear=false;
      for (int j=0;j<radar.count;j++)
        if (x[j]>l-5 && x[j]<l+w+5 && y[j]>t-5 && y[j]<t+39) clear=false;
      if (!clear) continue;
      lx[labels]=l; ly[labels]=t; lw[labels++]=w;
      frame.drawLine(x[i],y[i],side>0?l:l+w-1,t+17,GREEN);
      frame.fillRect(l,t,w,34,TFT_BLACK);
      frame.drawRect(l,t,w,34,0x0320);
      label(p.id,l+4,t+3,WHITE);
      label(level,l+4,t+18,GREEN);
      break;
    }
  }
  for (int i=radar.count-1;i>=0;i--) {
    const Target &p=radar.aircraft[i];
    float a=radians(p.course);
    if (p.course>=0) frame.drawLine(x[i],y[i],x[i]+lroundf(13*sinf(a)),y[i]-lroundf(13*cosf(a)),WHITE);
    frame.fillRect(x[i]-3,y[i]-3,7,7,TFT_BLACK);
    frame.fillRect(x[i]-2,y[i]-2,5,5,GREEN);
    frame.fillRect(x[i],y[i],1,1,WHITE);
  }
}

// Flight-deck chronometer: UTC primary, local secondary, METAR panel.
void cell(const char *name, const String &value, int x, int y, uint16_t color = WHITE) {
  label(name,x,y,DIM);
  label(value,x,y+16,color);
}
void drawClock() {
  using namespace Instrument;
  time_t now=time(nullptr),local=now+lroundf(cfg.tz*3600);
  struct tm z,t;
  gmtime_r(&now,&z);
  gmtime_r(&local,&t);
  const bool synced=timeReady();
  char day[8],date[12],lcl[8];
  strftime(day,sizeof(day),"%a",&t);
  strftime(date,sizeof(date),"%d %b",&t);
  strftime(lcl,sizeof(lcl),"%H:%M",&t);
  label("UTC",12,12,CYAN);
  label(synced ? String(day)+" "+date : String("SYNCING"),228,12,synced?WHITE:AMBER,TR_DATUM);
  constexpr int w=38,h=56,weight=8,top=34,left=33;
  pairDigits(synced?z.tm_hour:-1,left,top,w,h,weight,WHITE);
  frame.fillRect(117,top+14,7,8,WHITE);
  frame.fillRect(117,top+h-22,7,8,WHITE);
  pairDigits(synced?z.tm_min:-1,left+2*w+5+12,top,w,h,weight,WHITE);
  for (int i=0;i<60;i++) {
    const int x=12+i*216/60, tall=i%15 ? 5 : 9;
    frame.fillRect(x,105-tall,2,tall,synced && i<=z.tm_sec ? GREEN : GRID);
  }
  frame.drawRect(12,112,124,30,GRID);
  label("LCL",18,120,DIM);
  text(synced?lcl:"--:--",130,114,WHITE,4,TR_DATUM);
  frame.drawRect(140,112,88,30,GRID);
  label("WX",146,120,DIM);
  label(cfg.icao[0]?cfg.icao:"LOCAL",222,120,WHITE,TR_DATUM);
  frame.fillRect(12,148,216,81,PANEL);
  if (!weatherTime || millis()-weatherTime>=1800000) {
    label("AWAITING WX",120,188,DIM,MC_DATUM);
    return;
  }
  frame.drawLine(120,152,120,224,GRID);
  frame.drawLine(16,188,224,188,GRID);
  char wind[16];
  if (weather.direction<0) snprintf(wind,sizeof(wind),"VRB/%02dKT",weather.wind);
  else snprintf(wind,sizeof(wind),"%03d/%02dKT",int(lroundf(weather.direction))%360,weather.wind);
  cell("WIND",wind,18,153);
  cell("QNH",String(weather.pressure,0),128,153,CYAN);
  cell("TEMP",String(weather.temp,0)+"`C",18,194);
  cell("RH",String(weather.humidity,0)+"%",128,194);
}

// A remote preview reuses the sprite but never pushes to the physical panel.
void paintScreen(uint8_t app, bool sample=false) {
  shownApp = 0;
  frame.fillSprite(TFT_BLACK);
  if (app == ND && sample) {
    const Flight example{226,250,211,13.7f,258,12000,"DUBAI",{true,true,true,false}};
    drawND(example,true);
  } else if (app == ND) drawND(flight,live());
  else if (app == RADAR) drawRadar();
  else drawClock();
  if (!sample && app==activeApp && button.pressed) {
    uint32_t elapsed=millis()-button.downAt;
    if (elapsed<TouchInput::holdMs) {
      frame.fillRect(12,229,216,3,PANEL);
      frame.fillRect(12,229,1+elapsed*215/TouchInput::holdMs,3,CYAN);
    }
  }
}
void drawApp() {
  paintScreen(activeApp);
  frame.pushSprite(0, 0);
  shownApp = activeApp;
}
