#pragma once
#include <initializer_list>

// Two further clock faces beside the square aviator dial. Every element shows
// live data at the desk; with the simulator connected some switch to flight
// data (heading, ground speed, altitude, waypoint).
constexpr uint16_t rgb(int r, int g, int b) { return uint16_t((r&0xF8)<<8 | (g&0xFC)<<3 | b>>3); }

struct ClockTime { struct tm z, t; bool synced; };
ClockTime clockNow() {
  ClockTime c;
  const time_t now=frameTime, local=now+lroundf(cfg.tz*3600);
  gmtime_r(&now,&c.z);
  gmtime_r(&local,&c.t);
  c.synced=timeReady();
  return c;
}
bool weatherFresh() { return weatherTime && millis()-weatherTime < 1800000; }
// Steadman apparent temperature (shade), wind in knots.
float feelsLike(float t, float rh, float kt) {
  const float e=rh/100*6.105f*expf(17.27f*t/(237.7f+t));
  return t+0.33f*e-0.70f*kt*0.5144f-4.0f;
}
const char *skyCover(int oktas) {
  return oktas<0 ? "---" : oktas==0 ? "CLR" : oktas<=2 ? "FEW" : oktas<=4 ? "SCT" : oktas<=7 ? "BKN" : "OVC";
}
String windText() {
  char s[16];
  snprintf(s,sizeof(s),"%03d`/%02dKT",weather.direction<0 ? 0 : weather.direction,weather.wind);
  return s;
}
String utcOffset() {
  char s[12];
  const int q=int(lroundf(cfg.tz*4)), h=abs(q)/4, m=abs(q)%4*15;
  if (m) snprintf(s,sizeof(s),"LOC (%c%02d:%02d)",q<0?'-':'+',h,m);
  else snprintf(s,sizeof(s),"LOC (%c%02d)",q<0?'-':'+',h);
  return s;
}

// Text runs mixing faces and colours on one line; y is the centre of capitals.
struct Part { const Smooth::Face *face; String text; uint16_t color; };
int partsWidth(std::initializer_list<Part> list, int gap) {
  int w=0;
  for (const Part &p : list) w+=Smooth::textWidth(*p.face,p.text)+gap;
  return list.size() ? w-gap : 0;
}
void parts(int x, int y, std::initializer_list<Part> list, Smooth::Align align=Smooth::Align::Left, int gap=3) {
  const int w=partsWidth(list,gap);
  if (align==Smooth::Align::Center) x-=w/2;
  else if (align==Smooth::Align::Right) x-=w;
  for (const Part &p : list) {
    Smooth::draw(*p.face,p.text,x,y,p.color);
    x+=Smooth::textWidth(*p.face,p.text)+gap;
  }
}
// Largest face that fits the width.
const Smooth::Face &fit(const String &s, int width) {
  return Smooth::textWidth(Smooth::tiny,s)<=width ? Smooth::tiny : Smooth::micro;
}

void skyIcon(int cx, int cy, int oktas, bool known, uint16_t bg) {
  if (known && oktas<=4) {
    const int sx=oktas==0 ? cx : cx-4, sy=oktas==0 ? cy : cy-3;
    for (int a=0;a<360;a+=45) {
      float x0,y0,x1,y1;
      dialPoint(a,8,sx,sy,x0,y0);
      dialPoint(a,11,sx,sy,x1,y1);
      stroke(x0,y0,x1,y1,1.6f,AMBER);
    }
    gfx.fillSmoothCircle(sx,sy,6,AMBER,bg);
    if (oktas==0) return;
  }
  const uint16_t cloud=known ? WHITE : DIM;
  gfx.fillSmoothCircle(cx-4,cy+4,4,cloud);
  gfx.fillSmoothCircle(cx+2,cy+1,6,cloud);
  gfx.fillSmoothCircle(cx+7,cy+4,4,cloud);
  gfx.fillRect(cx-4,cy+4,12,5,cloud);
}

// ---------------------------------------------------------------- Pilot ----
// Luminous field-watch dial in a square case with corner sub-displays.
void bezelCircle(int cx, int cy, uint16_t steel, uint16_t face, uint16_t caseColor) {
  gfx.fillSmoothCircle(cx,cy,24,steel,caseColor);
  gfx.fillSmoothCircle(cx,cy,22,face,steel);
}
void cornerReading(int cx, int cy, const String &title, const String &value, uint16_t ink) {
  Smooth::draw(Smooth::micro,title,cx,cy-9,DIM,Smooth::Align::Center);
  Smooth::draw(fit(value,36),value,cx,cy+6,ink,Smooth::Align::Center);
}
void skeletonHand(float degrees, float length, float width, uint16_t ink, uint16_t hollow) {
  const float x=sinf(radians(degrees)), y=-cosf(radians(degrees));
  auto at=[&](float r, float &px, float &py) { px=120+x*r; py=122+y*r; };
  float ax,ay,bx,by,cx,cy,dx,dy;
  at(-8,ax,ay); at(14,bx,by); at(length,cx,cy);
  gfx.drawWideLine(ax,ay,bx,by,3.0f,ink);
  gfx.drawWedgeLine(bx,by,cx,cy,width,1.2f,ink);
  at(18,dx,dy); at(length-7,cx,cy);
  gfx.drawWedgeLine(dx,dy,cx,cy,width-1.7f,0.3f,hollow);
}
void verticalGauge(int x, float fraction, bool known, uint16_t fill, uint16_t ink, uint16_t caseColor,
                   uint16_t steel, uint16_t face, bool colourTicks) {
  constexpr int top=62, height=116;
  gfx.fillSmoothRoundRect(x,top,13,height,4,steel,caseColor);
  gfx.fillSmoothRoundRect(x+1,top+1,11,height-2,3,face,steel);
  for (int i=0;i<=6;i++) {
    const int y=top+height-6-i*(height-12)/6;
    const uint16_t tick=colourTicks ? (i<2 ? BLUE : i<4 ? GREEN : i<5 ? AMBER : RED) : DIM;
    gfx.drawFastHLine(x+3,y,7,tick);
  }
  if (!known) return;
  fraction=constrain(fraction,0.f,1.f);
  const int y=top+height-6-int(lroundf(fraction*(height-12)));
  if (fill!=face) gfx.fillRect(x+4,y,5,top+height-6-y,fill);
  gfx.fillSmoothRoundRect(x+2,y-2,9,5,2,ink,face);
}
void drawPilot() {
  using Smooth::Align;
  constexpr uint16_t CASE=rgb(30,33,35), STEEL=rgb(92,98,100), FACE=rgb(6,8,8);
  constexpr uint16_t LUME=rgb(150,255,160), LUMEDIM=rgb(64,130,76), INNER=rgb(15,18,18), GHOST=rgb(18,42,26);
  const ClockTime c=clockNow();
  const bool wx=weatherFresh(), sim=live();
  frame.fillSprite(CASE);

  // Top: digital local time with unlit segments behind, and UTC.
  gfx.fillSmoothRoundRect(55,5,130,31,6,STEEL,CASE);
  gfx.fillSmoothRoundRect(56,6,128,29,5,rgb(5,12,8),STEEL);
  Instrument::pairDigits(88,60,10,12,21,3,GHOST);
  Instrument::pairDigits(88,98,10,12,21,3,GHOST);
  Instrument::pairDigits(c.synced ? c.t.tm_hour : -1,60,10,12,21,3,LUME);
  Instrument::pairDigits(c.synced ? c.t.tm_min : -1,98,10,12,21,3,LUME);
  gfx.fillRect(93,14,3,3,LUME);
  gfx.fillRect(93,24,3,3,LUME);
  char zulu[8];
  snprintf(zulu,sizeof(zulu),"%02d%02dZ",c.z.tm_hour,c.z.tm_min);
  Smooth::draw(Smooth::micro,"UTC",133,14,DIM);
  Smooth::draw(Smooth::tiny,c.synced ? zulu : "----Z",133,27,WHITE);

  // Corner sub-displays.
  bezelCircle(27,29,STEEL,FACE,CASE);
  const int dbm=wifiDbm();
  cornerReading(27,29,"WIFI",dbm ? String(dbm) : String("OFF"),dbm>-70 ? LUME : AMBER);
  bezelCircle(213,29,STEEL,FACE,CASE);
  if (sim) {
    const int alt=flight.altitude;
    cornerReading(213,29,alt<10000 ? "ALT" : "FL",alt<10000 ? String(alt) : String(alt/100),WHITE);
  } else cornerReading(213,29,"QNH",wx ? String(weather.pressure,0) : String("----"),WHITE);
  bezelCircle(27,211,STEEL,FACE,CASE);
  cornerReading(27,211,cfg.icao[0] ? "METAR" : "MODEL",cfg.icao[0] ? String(cfg.icao) : String("GRID"),WHITE);
  bezelCircle(213,211,STEEL,FACE,CASE);
  skyIcon(212,205,weather.oktas,wx && weather.oktas>=0,FACE);
  char okta[6];
  snprintf(okta,sizeof(okta),"%d/8",weather.oktas);
  Smooth::draw(Smooth::micro,wx && weather.oktas>=0 ? okta : "-/8",213,223,DIM,Align::Center);

  // Side gauges: temperature (-10 to 50 C) and relative humidity.
  verticalGauge(4,(weather.temp+10)/60,wx,FACE,LUME,CASE,STEEL,FACE,true);
  verticalGauge(223,weather.humidity/100,wx,LUMEDIM,LUME,CASE,STEEL,FACE,false);
  Smooth::draw(Smooth::micro,"T",11,184,DIM,Align::Center);
  Smooth::draw(Smooth::micro,"RH",229,184,DIM,Align::Center);

  // Dial.
  gfx.fillSmoothCircle(120,122,85,STEEL,CASE);
  gfx.fillSmoothCircle(120,122,83,FACE,STEEL);
  float x0,y0,x1,y1;
  for (int i=0;i<60;i++) {
    dialPoint(i*6,i%5 ? 76 : 71,120,122,x0,y0);
    dialPoint(i*6,81,120,122,x1,y1);
    stroke(x0,y0,x1,y1,i%5 ? 1.2f : 2.8f,i%5 ? LUMEDIM : LUME);
  }
  for (int h=1;h<=12;h++) {
    dialPoint(h*30,61,120,122,x0,y0);
    Smooth::draw(Smooth::mid,String(h),lroundf(x0),lroundf(y0),LUME,Align::Center);
  }
  // Inner compass card: north-up at the desk, heading-up in the simulator.
  // The cyan marker is where the wind comes from.
  const float card=sim ? flight.heading : 0;
  gfx.fillSmoothCircle(120,122,47,rgb(70,76,78),FACE);
  gfx.fillSmoothCircle(120,122,46,INNER,rgb(70,76,78));
  for (int a=0;a<360;a+=10) {
    dialPoint(a-card,a%30 ? 44 : 42,120,122,x0,y0);
    dialPoint(a-card,46,120,122,x1,y1);
    stroke(x0,y0,x1,y1,1.0f,DIM);
  }
  for (int n=0;n<12;n++) {
    dialPoint(n*30-card,35,120,122,x0,y0);
    Smooth::draw(Smooth::micro,String(n*3),lroundf(x0),lroundf(y0),n%3 ? DIM : WHITE,Align::Center);
  }
  pointer(0,40,47,7,120,122,WHITE);
  if (wx && weather.direction>=0) pointer(weather.direction-card,40,47,8,120,122,CYAN);

  // Bottom readout.
  gfx.fillSmoothRoundRect(55,209,130,29,6,STEEL,CASE);
  gfx.fillSmoothRoundRect(56,210,128,27,5,rgb(10,12,12),STEEL);
  if (wx) {
    parts(120,217,{{&Smooth::micro,"TEMP",DIM},{&Smooth::tiny,String(weather.temp,0)+"`",WHITE},
                   {&Smooth::micro," FEEL",DIM},
                   {&Smooth::tiny,String(feelsLike(weather.temp,weather.humidity,weather.wind),0)+"`",WHITE}},
          Align::Center);
    parts(120,230,{{&Smooth::micro,"WIND",DIM},{&Smooth::tiny,windText(),WHITE}},Align::Center);
  } else Smooth::draw(Smooth::tiny,"NO WEATHER",120,223,AMBER,Align::Center);

  if (c.synced) {
    const float minute=c.t.tm_min+c.t.tm_sec/60.f, hour=(c.t.tm_hour%12)*30+minute/2;
    skeletonHand(hour,42,4.6f,WHITE,FACE);
    skeletonHand(minute*6,64,3.9f,WHITE,FACE);
    float sx0,sy0,sx1,sy1;
    dialPoint(c.t.tm_sec*6,-16,120,122,sx0,sy0);
    dialPoint(c.t.tm_sec*6,74,120,122,sx1,sy1);
    stroke(sx0,sy0,sx1,sy1,1.4f,LUME);
    gfx.fillSmoothCircle(120,122,5,STEEL);
    gfx.fillSmoothCircle(120,122,2,FACE);
  }
}

// ---------------------------------------------------------------- Glass ----
// Glass-cockpit page: header clock, three tapes and status rows.
constexpr uint16_t G_BG=rgb(6,10,16), G_TAPE=rgb(18,26,38), G_LINE=rgb(50,62,78);
constexpr uint16_t G_GREEN=rgb(70,235,130), G_CYAN=rgb(90,215,240), G_AMBER=rgb(255,178,40);
void verticalTape(int x, int w, bool ticksRight, float value, float pxPerUnit, int tick, int labelEvery,
                  bool known, const String &shown, uint16_t ink) {
  constexpr int top=74, bottom=170, mid=122;
  gfx.fillRect(x,top,w,bottom-top,G_TAPE);
  if (known) {
    const int range=int((mid-top)/pxPerUnit)+tick;
    const int first=int(floorf((value-range)/tick))*tick;
    for (int n=first;n<=value+range;n+=tick) {
      const int y=mid-int(lroundf((n-value)*pxPerUnit));
      if (y<top+2 || y>bottom-2) continue;
      const bool major=n%labelEvery==0;
      const int len=major ? 7 : 4;
      gfx.drawFastHLine(ticksRight ? x+w-len : x,y,len,WHITE);
      if (major && abs(y-mid)>12)
        Smooth::draw(Smooth::micro,String(n),ticksRight ? x+w-10 : x+10,y,DIM,
                     ticksRight ? Smooth::Align::Right : Smooth::Align::Left);
    }
  }
  gfx.fillRect(x-2,mid-10,w+4,20,G_BG);
  gfx.drawRect(x-2,mid-10,w+4,20,ink);
  Smooth::draw(fit(shown,w-2),shown,x+w/2,mid,ink,Smooth::Align::Center);
}
void headingTape(float value, bool known) {
  constexpr int left=44, right=196, y0=54, y1=72, mid=120;
  gfx.fillRect(left,y0,right-left,y1-y0,G_TAPE);
  if (known) {
    for (int d=-30;d<=30;d+=5) {
      const int deg=(int(floorf(value/5))*5+d+360)%360;
      const float offset=(deg-value>180 ? deg-value-360 : deg-value<-180 ? deg-value+360 : deg-value);
      const int x=mid+int(lroundf(offset*3));
      if (x<left+4 || x>right-4) continue;
      gfx.drawFastVLine(x,y1-(deg%10 ? 3 : 6),deg%10 ? 3 : 6,WHITE);
      if (deg%10==0 && abs(x-mid)>22) {
        char n[4];
        snprintf(n,sizeof(n),"%03d",deg);
        Smooth::draw(Smooth::micro,n,x,y0+7,DIM,Smooth::Align::Center);
      }
    }
  }
  char n[4];
  snprintf(n,sizeof(n),"%03d",known ? int(lroundf(value))%360 : 0);
  gfx.fillRect(101,y0-1,38,y1-y0+2,G_BG);
  gfx.drawRect(101,y0-1,38,y1-y0+2,G_GREEN);
  Smooth::draw(Smooth::tiny,known ? n : "---",120,(y0+y1)/2,G_GREEN,Smooth::Align::Center);
  gfx.fillTriangle(115,y1+3,125,y1+3,120,y1+8,WHITE);
}
void airliner(float cx, float cy, uint16_t ink) {
  gfx.drawWideLine(cx,cy-13,cx,cy+13,4.2f,ink);
  gfx.drawWedgeLine(cx,cy-1,cx-20,cy+6,3.0f,0.9f,ink);
  gfx.drawWedgeLine(cx,cy-1,cx+20,cy+6,3.0f,0.9f,ink);
  gfx.drawWedgeLine(cx,cy+10,cx-8,cy+14,1.8f,0.7f,ink);
  gfx.drawWedgeLine(cx,cy+10,cx+8,cy+14,1.8f,0.7f,ink);
}
void drawGlass() {
  using Smooth::Align;
  const ClockTime c=clockNow();
  const bool wx=weatherFresh(), sim=live();
  frame.fillSprite(G_BG);

  // Header.
  Smooth::draw(Smooth::micro,"MODE",6,8,DIM);
  Smooth::draw(Smooth::mid,sim ? "SIM" : "DESK",6,23,G_CYAN);
  const int dbm=wifiDbm();
  Smooth::draw(Smooth::micro,dbm ? "WIFI OK" : "NO WIFI",6,39,dbm ? G_GREEN : G_AMBER);
  char utc[16], local[10];
  snprintf(utc,sizeof(utc),"UTC %02d:%02d:%02dZ",c.z.tm_hour,c.z.tm_min,c.z.tm_sec);
  snprintf(local,sizeof(local),"%02d:%02d:%02d",c.t.tm_hour,c.t.tm_min,c.t.tm_sec);
  Smooth::draw(Smooth::micro,c.synced ? utc : "UTC --:--:--Z",120,7,G_AMBER,Align::Center);
  Smooth::draw(Smooth::large,c.synced ? local : "--:--:--",120,24,G_GREEN,Align::Center);
  Smooth::draw(Smooth::micro,utcOffset(),120,41,G_CYAN,Align::Center);
  Smooth::draw(Smooth::micro,cfg.icao[0] ? "METAR" : "MODEL",234,8,DIM,Align::Right);
  const String station=cfg.icao[0] ? String(cfg.icao) : String("GRID");
  const int bw=Smooth::textWidth(Smooth::tiny,station)+10;
  gfx.fillSmoothRoundRect(234-bw,15,bw,17,4,G_AMBER,G_BG);
  Smooth::draw(Smooth::tiny,station,234-bw/2,23,TFT_BLACK,Align::Center);
  char sky[10];
  snprintf(sky,sizeof(sky),"%s %d/8",skyCover(weather.oktas),weather.oktas);
  Smooth::draw(Smooth::micro,wx && weather.oktas>=0 ? sky : "SKY ---",234,40,G_AMBER,Align::Right);
  gfx.drawFastHLine(0,49,240,G_LINE);

  // Heading tape: aircraft heading in the simulator, wind direction at the desk.
  headingTape(sim ? flight.heading : weather.direction,sim || (wx && weather.direction>=0));
  Smooth::draw(Smooth::micro,sim ? "HDG" : "WIND FROM",120,85,DIM,Align::Center);

  // Left tape: ground speed or temperature. Right tape: altitude or QNH.
  Smooth::draw(Smooth::micro,sim ? "GS" : "TEMP",4,63,DIM);
  Smooth::draw(Smooth::micro,sim ? "ALT" : "QNH",236,63,DIM,Align::Right);
  if (sim) {
    verticalTape(4,38,true,flight.speed,2,5,10,true,String(flight.speed),G_GREEN);
    verticalTape(198,38,false,flight.altitude,0.2f,100,500,true,String(flight.altitude),G_CYAN);
  } else {
    verticalTape(4,38,true,weather.temp,4,1,5,wx,wx ? String(weather.temp,0)+"`" : String("--"),G_GREEN);
    verticalTape(198,38,false,weather.pressure,6,1,2,wx,wx ? String(weather.pressure,0) : String("----"),G_CYAN);
  }
  Smooth::draw(Smooth::micro,sim ? "KT" : "`C",23,177,DIM,Align::Center);
  Smooth::draw(Smooth::micro,sim ? "FT" : "HPA",217,177,DIM,Align::Center);

  // Centre: aircraft with track and next waypoint, or a wind arrow at the desk.
  if (sim) {
    airliner(120,124,WHITE);
    char trk[12], wpt[24];
    snprintf(trk,sizeof(trk),"TRK %03d",int(lroundf(flight.track))%360);
    snprintf(wpt,sizeof(wpt),"%s %.1fNM",flight.waypoint,flight.distance);
    Smooth::draw(Smooth::micro,trk,120,100,G_GREEN,Align::Center);
    Smooth::draw(Smooth::micro,wpt,120,156,PINK,Align::Center);
  } else {
    if (wx && weather.direction>=0) {
      // Arrow from the upwind side, through the aircraft, downwind.
      float x0,y0,x1,y1,x2,y2,x3,y3;
      dialPoint(weather.direction,40,120,126,x0,y0);
      dialPoint(weather.direction+180,40,120,126,x1,y1);
      gfx.drawWideLine(x0,y0,x1,y1,2.4f,G_CYAN);
      dialPoint(weather.direction+180,48,120,126,x2,y2);
      dialPoint(weather.direction+180-12,34,120,126,x3,y3);
      polygon(x2,y2,x3,y3,x1,y1,G_CYAN);
      dialPoint(weather.direction+180+12,34,120,126,x3,y3);
      polygon(x2,y2,x1,y1,x3,y3,G_CYAN);
    }
    airliner(120,126,WHITE);
    Smooth::draw(Smooth::tiny,wx ? String(weather.wind)+" KT" : String("-- KT"),120,163,G_CYAN,Align::Center);
  }

  // Weather and status rows.
  gfx.drawFastHLine(0,183,240,G_LINE);
  if (wx) {
    parts(6,192,{{&Smooth::micro,"WX",DIM},{&Smooth::tiny,String(weather.temp,0)+"`C",WHITE},
                 {&Smooth::micro," FEELS",DIM},
                 {&Smooth::tiny,String(feelsLike(weather.temp,weather.humidity,weather.wind),0)+"`C",WHITE}});
    parts(234,192,{{&Smooth::micro,"RH",DIM},{&Smooth::tiny,String(weather.humidity,0)+"%",G_CYAN}},Align::Right);
    parts(6,207,{{&Smooth::micro,"WIND",DIM},{&Smooth::tiny,windText(),WHITE}});
  } else Smooth::draw(Smooth::tiny,"WEATHER UNAVAILABLE",6,192,G_AMBER);
  char day[16];
  strftime(day,sizeof(day),"%a %d %b",&c.t);
  Smooth::draw(Smooth::tiny,c.synced ? day : "SYNCING",234,207,WHITE,Align::Right);
  gfx.drawFastHLine(0,216,240,G_LINE);
  parts(6,228,{{&Smooth::micro,"RSSI",DIM},{&Smooth::tiny,dbm ? String(dbm) : String("--"),G_GREEN}});
  parts(120,228,{{&Smooth::micro,"MEM",DIM},{&Smooth::tiny,String(heapFree()/1024)+"K",G_GREEN}},Align::Center);
  Smooth::draw(Smooth::micro,"V" FW_VERSION,234,228,DIM,Align::Right);
}

void drawClock() {
  if (cfg.clockTheme==1) drawPilot();
  else if (cfg.clockTheme==2) drawGlass();
  else drawAviator();
}
