#pragma once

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
        frame.fillRect(x+start*2,y+row*2,2*(col-start+1),2,color);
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
      frame.drawFastHLine(x+edge,top+i,w-2*edge,ink);
    }
  };
  auto vertical=[&](int left,int top,int bottom) {
    for(int i=0;i<weight;i++) {
      int edge=1+abs(i-half);
      frame.drawLine(left+i,top+edge,left+i,bottom-edge,ink);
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
