#pragma once

// Only the Arduino loop owns the SPI bus, including all OTA progress frames.
constexpr uint16_t WHITE = TFT_WHITE, CYAN = TFT_CYAN, GREEN = TFT_GREEN;
constexpr uint16_t PINK = TFT_MAGENTA, AMBER = 0xFE40, DIM = 0x8CF6;
constexpr uint16_t PANEL = 0x2108, GRID = 0x0326;

void text(const String &s, int x, int y, uint16_t color, int font = 2, int datum = TL_DATUM) {
  frame.setTextDatum(datum);
  frame.setTextColor(color);
  frame.drawString(s, x, y, font);
  // Transparent overstrike thickens the 16 px face without scaling its spacing.
  if (font == 2) frame.drawString(s, x+1, y, font);
}
void center(const String &s, int y, uint16_t color, int font = 2) {
  text(s, 120, y, color, font, MC_DATUM);
}
void showMessage(const String &title, const String &subtitle) {
  if (!displayReady) return;
  frame.fillSprite(TFT_BLACK);
  center(title, 92, WHITE, 4);
  center(subtitle, 134, CYAN);
  frame.pushSprite(0, 0);
}
void showNetwork(const String &name, const String &ip, bool portal) {
  if (!displayReady) return;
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
int arcY(float degrees, int radius) { return 185 - lroundf(cosf(radians(degrees)) * radius); }
void spoke(float a, int inner, int outer, uint16_t color) {
  frame.drawLine(arcX(a, inner), arcY(a, inner), arcX(a, outer), arcY(a, outer), color);
}
void drawND(const Flight &data, bool on) {
  bool route = on && data.waypoint[0];
  float hdg = on ? data.heading : 0;
  for (int a = -90; a < 90; ++a) {
    for (int r : {72, 144})
      frame.drawLine(arcX(a,r), arcY(a,r), arcX(a+1,r), arcY(a+1,r), r == 72 ? GRID : WHITE);
  }
  if (on) {
    float selected = remainderf(data.selected - hdg, 360);
    for (int r = 16; r < 142; r += 10) spoke(selected, r, r + 5, CYAN);
    // Pin an off-scale bug to the appropriate edge, not the opposite bearing.
    float bug = constrain(selected, -50.f, 50.f);
    for (int side : {-1, 1}) {
      float edge = bug + side * 3;
      frame.drawLine(arcX(bug,144), arcY(bug,144), arcX(edge,151), arcY(edge,151), CYAN);
      spoke(edge, 140, 151, CYAN);
    }
    if (route) {
      float a = remainderf(data.track - hdg, 360);
      // The bridge supplies distance and desired track, not a geographic
      // waypoint bearing. Show remaining leg length along the DTK line.
      int leg=NavScale::distancePixels(data.distance,cfg.navRange);
      int end=leg<0 ? 144 : leg;
      spoke(a, 0, end, PINK);
      frame.drawLine(121,185,arcX(a,end)+1,arcY(a,end),PINK);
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
      spoke(a, b % 30 ? 137 : 133, 144, WHITE);
      if (b % 30 == 0) {
        int x=arcX(a,122),y=arcY(a,122);
        frame.fillRect(x-10,y-8,20,16,TFT_BLACK);
        text(String(b / 10),x,y,WHITE,2,MC_DATUM);
      }
    }
  }
  text("FMS1", 3, 1, GREEN);
  text("DTK" + (route ? bearing(data.track) : String("---")), 41, 1, PINK);
  String waypoint=route ? data.waypoint : "----";
  text(waypoint.length()>6 ? waypoint.substring(0,10) : "WPT "+waypoint, 3, 17, PINK);
  text((route ? String(data.distance,data.distance<1000?1:0) : String("--")) + " NM", 3, 33, WHITE);
  frame.drawRect(93, 3, 54, 30, WHITE);
  center(on ? bearing(hdg) : String("---"), 18, WHITE, 4);
  frame.fillTriangle(116,33,124,33,120,40,WHITE);
  text("HDG", 234, 2, CYAN, 2, TR_DATUM);
  text(on ? bearing(data.selected) : String("---"), 235, 19, CYAN, 4, TR_DATUM);
  text(String(cfg.navRange)+" NM",234,47,GREEN,2,TR_DATUM);
  text(cfg.navRange==5 ? String("2.5") : String(cfg.navRange/2),201,134,GREEN,2,MC_DATUM);
  frame.fillRect(0,160,80,46,TFT_BLACK);
  frame.fillRect(158,160,82,46,TFT_BLACK);
  text("GS KT", 5, 161, CYAN);
  text(on ? String(data.speed) : String("---"), 5, 178, WHITE, 4);
  text("ALT FT", 234, 161, CYAN, 2, TR_DATUM);
  text(on ? String(data.altitude) : String("-----"), 235, 178, WHITE, 4, TR_DATUM);
  if (!on) center("WAITING FOR MSFS", 94, AMBER);
  frame.fillTriangle(120,169,117,198,123,198,WHITE);
  frame.fillTriangle(120,180,103,190,137,190,WHITE);
  frame.fillTriangle(120,193,113,199,127,199,WHITE);
  frame.fillRect(0, 207, 240, 33, TFT_BLACK);
  frame.drawFastHLine(5, 208, 230, PANEL);
  const char *labels[] = {"NAV","BCN","STRB","TAXI"};
  for (int i = 0; i < 4; ++i) {
    bool lit = on && data.lights[i];
    int x = 4 + i * 59;
    frame.fillRoundRect(x, 215, 54, 20, 9, lit ? GREEN : PANEL);
    text(labels[i], x+27, 225, lit ? TFT_BLACK : WHITE, 2, MC_DATUM);
  }
}

// One revolution per ADS-B polling period. Composite directly in the RGB332
// sprite. Two fixed-point dot products avoid per-pixel trig or a second sprite.
void sweepScope(float angle) {
  uint8_t *pixels = static_cast<uint8_t *>(frame.getPointer());
  const int sx = lroundf(256*sinf(angle)), sy = -lroundf(256*cosf(angle));
  const uint8_t tones[] = {0,0x04,0x08,0x0c}; // sea, land, built-up, roads
  for (int y=-100; y<100; ++y) {
    for (int x=-100; x<100; ++x) {
      if (x*x+y*y >= 10000) continue;
      const int p=(y+100)*200+x+100;
      uint8_t value=mapPixels ? tones[(mapPixels[p/4]>>((p%4)*2))&3] : 0x04;
      const int along=x*sx+y*sy, behind=x*sy-y*sx;
      if (along>0 && behind>=0 && behind<along*2) {
        // Ordered dithering softens the trailing edge with only 3 green bits.
        const int fade=16-(behind*8/along);
        int glow=(fade+((x&1)*2+(y&1)))/4;
        value+=4*glow;
      }
      pixels[(y+120)*240+x+120]=value;
    }
  }
  for (int r : {25,50,75,100,102}) frame.drawCircle(120,120,r,r==100?GREEN:0x0200);
  for (int i=0;i<36;i++) {
    float a=radians(i*10);
    int x=roundf(100*sinf(a)),y=-roundf(100*cosf(a));
    if (!(i%3)) frame.drawLine(120,120,120+x,120+y,0x0260);
    frame.drawLine(120+x,120+y,120+x*96/100,120+y*96/100,GREEN);
  }
  frame.drawLine(120,120,120+sx*100/256,120+sy*100/256,0xAFF5);
  frame.drawCircle(120,120,5,CYAN);
  frame.fillCircle(120,120,2,WHITE);
}

void drawRadar() {
  bool fresh = radarTime && millis()-radarTime < 20000;
  sweepScope((millis()%5000)*0.00125663706f);
  text("ADS-B", 3, 1, GREEN);
  text(String(cfg.radius)+" NM", 236, 1, WHITE, 2, TR_DATUM);
  center("N",8,WHITE);
  text("W",8,120,WHITE,2,MC_DATUM);
  text("E",231,120,WHITE,2,MC_DATUM);
  center("S",231,WHITE);
  text(mapPixels?"(c) OSM":"NO MAP", 3, 222, DIM);
  text(fresh ? String(radar.count)+" AC" : "NO FEED",236,222,fresh?GREEN:AMBER,2,TR_DATUM);
  if (!fresh || !radar.count) {
    frame.fillRoundRect(48,72,144,22,5,TFT_BLACK);
    center(!timeReady() ? "SYNCING TIME" : fresh ? "NO TRAFFIC" : "AWAITING ADS-B", 83, WHITE);
    return;
  }
  // Labels are nearest-first. Try both sides and avoid all target centers.
  int x[48],y[48],lx[4],ly[4],lw[4],labels=0;
  for (int i=0;i<radar.count;i++) {
    x[i]=120+roundf(radar.aircraft[i].x*100);
    y[i]=120+roundf(radar.aircraft[i].y*100);
  }
  for (int i=0;i<radar.count && labels<4;i++) {
    const Target &p=radar.aircraft[i];
    int w=max(48,int(frame.textWidth(p.id,2))+8);
    for (int side : {1,-1}) {
      int l=x[i]+(side>0?8:-8-w),t=constrain(y[i]-17,20,186);
      if (l<16 || l+w>224 || (l<126 && l+w>114 && t<126 && t+34>114)) continue;
      bool clear=true;
      for (int j=0;j<labels;j++)
        if (l<lx[j]+lw[j]+2 && l+w+2>lx[j] && abs(ly[j]-t)<36) clear=false;
      for (int j=0;j<radar.count;j++)
        if (x[j]>l-5 && x[j]<l+w+5 && y[j]>t-5 && y[j]<t+39) clear=false;
      if (!clear) continue;
      lx[labels]=l; ly[labels]=t; lw[labels++]=w;
      frame.drawLine(x[i],y[i],x[i]+side*9,t+17,GREEN);
      frame.fillRoundRect(l,t,w,34,4,TFT_BLACK);
      text(p.id,l+3,t,WHITE);
      char fl[12];
      snprintf(fl,sizeof(fl),"FL%03d",int(roundf(p.altitude/100.f)));
      text(p.altitude<0?"FL ---":fl,l+3,t+16,GREEN);
      break;
    }
  }
  for (int i=radar.count-1;i>=0;i--) {
    const Target &p=radar.aircraft[i];
    float a=radians(p.course);
    if (p.course>=0) frame.drawLine(x[i],y[i],x[i]+roundf(11*sinf(a)),y[i]-roundf(11*cosf(a)),GREEN);
    frame.drawCircle(x[i],y[i],4,0x04A0);
    frame.fillCircle(x[i],y[i],3,GREEN);
    frame.fillCircle(x[i],y[i],1,WHITE);
  }
}

// Instrument dial: angles are clockwise from twelve. The hour hand has a
// broad spade tip so it stays distinct from the longer minute needle.
void hand(float degrees, int length, int width, uint16_t color) {
  float x=sinf(radians(degrees)),y=-cosf(radians(degrees));
  int dx=roundf(-y*width),dy=roundf(x*width);
  int bx=120+roundf(x*(length-12)),by=99+roundf(y*(length-12));
  frame.fillTriangle(120,99,bx-dx,by-dy,bx+dx,by+dy,color);
  frame.fillTriangle(120+roundf(length*x),99+roundf(length*y),bx-dx,by-dy,bx+dx,by+dy,color);
  frame.drawLine(120,99,bx,by,color);
}
void drawClock() {
  time_t now=time(nullptr),local=now+lroundf(cfg.tz*3600);
  struct tm z,t;
  gmtime_r(&now,&z);
  gmtime_r(&local,&t);
  char day[8],date[12],clock[8],utc[8];
  strftime(day,sizeof(day),"%a",&t);
  strftime(date,sizeof(date),"%d %b",&t);
  strftime(clock,sizeof(clock),"%H:%M",&t);
  strftime(utc,sizeof(utc),"%H:%M",&z);
  bool synced=timeReady();
  frame.drawCircle(120,99,98,PANEL);
  frame.drawCircle(120,99,97,DIM);
  frame.drawCircle(120,99,95,PANEL);
  for (int i=0;i<60;i++) {
    float x=sinf(radians(i*6)),y=-cosf(radians(i*6));
    bool major=i%5==0;
    int inner=major?80:86;
    for (int j=major?-1:0;j<=(major?2:1);j++) {
      frame.drawLine(120+roundf(x*inner-y*j),99+roundf(y*inner+x*j),
                     120+roundf(x*92-y*j),99+roundf(y*92+x*j),WHITE);
    }
    if (major) text(String(i?i/5:12),120+roundf(66*x),99+roundf(66*y),WHITE,4,MC_DATUM);
  }
  if (synced) {
    text(day,4,2,DIM);
    text(date,236,2,WHITE,2,TR_DATUM);
    center("AERO",68,DIM);
    // Striped reference mark below the hub.
    for (int i=-2;i<=2;i++) {
      int x=116+i*6;
      frame.drawLine(x,123,x+8,133,DIM);
      frame.drawLine(x+1,123,x+9,133,DIM);
      frame.drawLine(x+2,123,x+10,133,DIM);
    }
    float minute=t.tm_min+t.tm_sec/60.f;
    float hour=(t.tm_hour%12)*30+minute/2;
    hand(hour,54,9,TFT_BLACK);
    hand(hour,51,7,WHITE);
    hand(minute*6,81,5,TFT_BLACK);
    hand(minute*6,79,3,WHITE);
    float a=radians(t.tm_sec*6);
    frame.drawLine(120-roundf(19*sinf(a)),99+roundf(19*cosf(a)),
                   120+roundf(87*sinf(a)),99-roundf(87*cosf(a)),0xFA00);
    frame.fillCircle(120,99,7,PANEL);
    frame.fillCircle(120,99,3,AMBER);
  } else center("SYNCING",99,AMBER);
  text("LCL",4,163,DIM);
  text(synced?clock:"--:--",4,180,WHITE);
  text("ZULU",235,163,CYAN,2,TR_DATUM);
  text(synced?utc:"--:--",235,180,WHITE,2,TR_DATUM);
  frame.fillRoundRect(2,200,236,39,6,PANEL);
  text(cfg.icao[0]?cfg.icao:"WX",9,202,CYAN);
  if (!weatherTime || millis()-weatherTime>=1800000) {
    center("Awaiting weather",225,DIM);
    return;
  }
  text(String(weather.temp,1)+"`C",9,219,WHITE);
  text("RH "+String(weather.humidity,0)+"%",78,202,WHITE);
  text("QNH "+String(weather.pressure,0),230,202,WHITE,2,TR_DATUM);
  String dir=weather.direction<0?"VRB":bearing(weather.direction);
  text("WIND "+dir+"/"+String(weather.wind)+" KT",230,219,WHITE,2,TR_DATUM);
}

// A remote preview reuses the sprite but never pushes to the physical panel.
void paintScreen(uint8_t app, bool sample=false) {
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
      frame.fillRect(0,236,240,4,PANEL);
      frame.fillRect(0,236,1+elapsed*239/TouchInput::holdMs,4,CYAN);
    }
  }
}
void drawApp() {
  paintScreen(activeApp);
  frame.pushSprite(0, 0);
}
