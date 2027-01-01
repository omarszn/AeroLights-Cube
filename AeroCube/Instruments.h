#pragma once
#include "ClockFonts.h"

// Anti-aliased lettering for the clock. Each glyph is an 8-bit coverage mask
// that is blended over whatever is already in the sprite, so no font library,
// file system or allocation is involved. y is the vertical centre of capitals.
namespace Smooth {
enum class Align : uint8_t { Left, Center, Right };
inline const Glyph *find(const Face &face, char c) {
  if (c>='a' && c<='z') c-=32;
  for (int i=0;i<face.count;i++) if (face.glyph[i].code==uint8_t(c)) return &face.glyph[i];
  return nullptr;
}
inline int textWidth(const Face &face, const String &s) {
  int w=0;
  for (unsigned i=0;i<s.length();++i) if (const Glyph *g=find(face,s[i])) w+=g->advance;
  return w;
}
inline void draw(const Face &face, const String &s, int x, int y, uint16_t color, Align align=Align::Left) {
  if (align==Align::Center) x-=textWidth(face,s)/2;
  else if (align==Align::Right) x-=textWidth(face,s);
  const int baseline=y+face.cap/2;
  for (unsigned i=0;i<s.length();++i) {
    const Glyph *g=find(face,s[i]);
    if (!g) continue;
    const uint8_t *alpha=face.alpha+g->offset;
    for (int row=0;row<g->h;row++) {
      const int py=baseline-g->dy+row;
      if (py<0 || py>=240) continue;
      for (int col=0;col<g->w;col++) {
        const uint8_t a=alpha[row*g->w+col];
        const int px=x+g->dx+col;
        if (!a || px<0 || px>=240) continue;
        gfx.drawPixel(px,py,a>=250 ? color : gfx.alphaBlend(a,color,gfx.readPixel(px,py)));
      }
    }
    x+=g->advance;
  }
}
inline int scaled(int value, int num, int den) {
  return (value * num + den / 2) / den;
}
inline int textWidth(const Face &face, const String &s, int num, int den) {
  return scaled(textWidth(face, s), num, den);
}
inline void drawScaled(const Face &face, const String &s, int x, int y, uint16_t color,
                       Align align, int num, int den) {
  if (align==Align::Center) x-=textWidth(face,s,num,den)/2;
  else if (align==Align::Right) x-=textWidth(face,s,num,den);
  const int baseline=y+scaled(face.cap,num,den)/2;
  for (unsigned i=0;i<s.length();++i) {
    const Glyph *g=find(face,s[i]);
    if (!g) continue;
    const uint8_t *alpha=face.alpha+g->offset;
    const int dw=max(1, scaled(g->w,num,den)), dh=max(1, scaled(g->h,num,den));
    const int dx=scaled(g->dx,num,den), dy=scaled(g->dy,num,den);
    for (int row=0;row<dh;row++) {
      const int py=baseline-dy+row;
      if (py<0 || py>=240) continue;
      const int srcRow=min(g->h-1, row*den/num);
      for (int col=0;col<dw;col++) {
        const int srcCol=min(g->w-1, col*den/num);
        const uint8_t a=alpha[srcRow*g->w+srcCol];
        const int px=x+dx+col;
        if (!a || px<0 || px>=240) continue;
        gfx.drawPixel(px,py,a>=250 ? color : gfx.alphaBlend(a,color,gfx.readPixel(px,py)));
      }
    }
    x+=scaled(g->advance,num,den);
  }
}
}

// Square instrument lettering, two physical pixels per stroke. Fixed pitch
// keeps columns still when numbers change. Each row uses the low five bits.
namespace Instrument {
constexpr int inset = 12, right = 240-inset;
constexpr uint8_t glyphs[][7] = {
  {14,17,17,17,17,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
  {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
  {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
  {14,17,17,15,1,1,14},
  {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {15,16,16,16,16,16,15},
  {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
  {15,16,16,23,17,17,15}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
  {7,2,2,2,2,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
  {17,27,21,21,17,17,17}, {17,25,25,21,19,19,17}, {14,17,17,17,17,17,14},
  {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
  {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
  {17,17,17,17,17,10,4}, {17,17,17,21,21,27,17}, {17,17,10,4,10,17,17},
  {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
  {0,0,0,31,0,0,0}, {1,1,2,4,8,16,16}, {0,0,0,0,0,0,4},
  {25,25,2,4,8,19,19}, {12,18,12,0,0,0,0}, {0,4,0,0,0,4,0},
  {0,0,0,0,0,0,0}
};
inline int indexOf(char c) {
  if (c>='0' && c<='9') return c-'0';
  if (c>='a' && c<='z') c-=32;
  if (c>='A' && c<='Z') return 10+c-'A';
  switch(c) {
    case '-':return 36; case '/':return 37; case '.':return 38;
    case '%':return 39; case '`':return 40; case ':':return 41;
    default:return 42;
  }
}
inline int width(const String &s) { return int(s.length())*12-2; }
void label(const String &s, int x, int y, uint16_t color, int datum=TL_DATUM) {
  if (datum==TR_DATUM) x-=width(s);
  if (datum==MC_DATUM) { x-=width(s)/2; y-=7; }
  for (unsigned i=0;i<s.length();++i,x+=12) {
    const auto &rows=glyphs[indexOf(s[i])];
    for (int row=0;row<7;row++) {
      for (int col=0;col<5;col++) {
        if (!(rows[row] & (16>>col))) continue;
        int start=col;
        while (col<4 && (rows[row] & (8>>col))) ++col;
        gfx.fillRect(x+start*2,y+row*2,2*(col-start+1),2,color);
      }
    }
  }
}

// Chamfered segments for the chronometer. No auxiliary font or framebuffer.
void digit(int n,int x,int y,int w,int h,int weight,uint16_t ink) {
  static constexpr uint8_t masks[]={0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f,0x40};
  const uint8_t lit=masks[n];
  const int half=weight/2, middle=(h-weight)/2;
  auto horizontal=[&](int top) {
    for(int i=0;i<weight;i++) {
      int edge=half+1+abs(i-half);
      gfx.drawFastHLine(x+edge,top+i,w-2*edge,ink);
    }
  };
  auto vertical=[&](int left,int top,int bottom) {
    for(int i=0;i<weight;i++) {
      int edge=1+abs(i-half);
      gfx.drawLine(left+i,top+edge,left+i,bottom-edge,ink);
    }
  };
  if (lit&1) horizontal(y);
  if (lit&2) vertical(x+w-weight,y+half,y+middle+half);
  if (lit&4) vertical(x+w-weight,y+middle+half,y+h-half-1);
  if (lit&8) horizontal(y+h-weight);
  if (lit&16) vertical(x,y+middle+half,y+h-half-1);
  if (lit&32) vertical(x,y+half,y+middle+half);
  if (lit&64) horizontal(y+middle);
}
void pairDigits(int value,int x,int y,int w,int h,int weight,uint16_t ink) {
  digit(value<0?10:value/10,x,y,w,h,weight,ink);
  digit(value<0?10:value%10,x+w+5,y,w,h,weight,ink);
}
}
