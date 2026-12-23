#pragma once

// The panel is composed in four 240x60 RGB565 bands through one 28,800-byte
// sprite. A full RGB565 frame would need 115,200 bytes, which leaves boards
// without PSRAM too little memory for TLS. Screen code draws in panel
// coordinates through `gfx`, which shifts everything into the current band;
// the sprite clips whatever falls outside it.
constexpr int BAND_ROWS = 60;
uint32_t frameMs;   // one timestamp per composed frame, so bands always match
time_t frameTime;
uint32_t frameHeap;
uint32_t heapFree();

struct Canvas {
  int top = 0;                      // panel row held in sprite row 0
  int clipTop = 0, clipBottom = 240;  // panel rows being painted
  void clip(int y0, int y1) {
    clipTop = y0;
    clipBottom = y1;
    frame.setViewport(0,y0-top,240,y1-y0,false);
  }
  void unclip() {
    clipTop = 0;
    clipBottom = 240;
    frame.resetViewport();
  }
  void drawPixel(int32_t x, int32_t y, uint32_t c) { frame.drawPixel(x,y-top,c); }
  uint16_t readPixel(int32_t x, int32_t y) { return frame.readPixel(x,y-top); }
  uint16_t alphaBlend(uint8_t a, uint16_t fg, uint16_t bg) { return frame.alphaBlend(a,fg,bg); }
  void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t c) { frame.drawLine(x0,y0-top,x1,y1-top,c); }
  void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t c) { frame.drawFastHLine(x,y-top,w,c); }
  void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t c) { frame.drawFastVLine(x,y-top,h,c); }
  void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { frame.drawRect(x,y-top,w,h,c); }
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c) { frame.fillRect(x,y-top,w,h,c); }
  void drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { frame.drawRoundRect(x,y-top,w,h,r,c); }
  void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c) { frame.fillRoundRect(x,y-top,w,h,r,c); }
  void drawCircle(int32_t x, int32_t y, int32_t r, uint32_t c) { frame.drawCircle(x,y-top,r,c); }
  void fillCircle(int32_t x, int32_t y, int32_t r, uint32_t c) { frame.fillCircle(x,y-top,r,c); }
  void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t c) {
    frame.fillTriangle(x0,y0-top,x1,y1-top,x2,y2-top,c);
  }
  void fillSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t c, uint32_t bg = 0x00FFFFFF) {
    frame.fillSmoothCircle(x,y-top,r,c,bg);
  }
  void fillSmoothRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t c, uint32_t bg = 0x00FFFFFF) {
    frame.fillSmoothRoundRect(x,y-top,w,h,r,c,bg);
  }
  void drawWideLine(float ax, float ay, float bx, float by, float w, uint32_t c, uint32_t bg = 0x00FFFFFF) {
    frame.drawWideLine(ax,ay-top,bx,by-top,w,c,bg);
  }
  void drawWedgeLine(float ax, float ay, float bx, float by, float ar, float br, uint32_t c, uint32_t bg = 0x00FFFFFF) {
    frame.drawWedgeLine(ax,ay-top,bx,by-top,ar,br,c,bg);
  }
  void setTextDatum(uint8_t d) { frame.setTextDatum(d); }
  void setTextColor(uint16_t c) { frame.setTextColor(c); }
  void drawString(const String &s, int32_t x, int32_t y, uint8_t font) { frame.drawString(s,x,y-top,font); }
};
Canvas gfx;

// Paint and push both bands. The caller holds the frame lock.
template <class Paint> void compose(Paint paint) {
  frameMs = millis();
  frameTime = time(nullptr);
  frameHeap = heapFree();
  for (int band=0; band<240; band+=BAND_ROWS) {
    gfx.top = band;
    paint();
    frame.pushSprite(0,band);
  }
  gfx.top = 0;
}
