// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../kernel/scanout_pixel.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <chrono>
#include <cstring>
using namespace idroid::hostlink;
int main() {
  for (uint32_t c=0;c<1024;++c) {
    const unsigned expected=c<384?0:c>894?255:(c-384+1)/2;
    assert(xr10_channel(c)==expected);
  }
  uint8_t p[4]={};
  xr10_to_rgba8(0xc0000000u | (894u<<20) | (640u<<10) | 384u,p);
  assert(p[0]==255 && p[1]==128 && p[2]==0 && p[3]==255);
  xr10_to_rgba8((384u<<20) | (384u<<10) | 894u,p);
  assert(p[0]==0 && p[1]==0 && p[2]==255 && p[3]==255);
  // Exhaust the 10-bit range in every channel, exercise padding and unaligned rows.
  for (uint32_t width : {1u, 3u, 4u, 5u, 1024u, 1170u}) {
    std::vector<uint8_t> in(width*4+9), out(width*4+9, 0x5a), ref=out;
    for (uint32_t i=0;i<width;++i) {
      uint32_t word=((i&1023)<<20) | (((i*17+2)&1023)<<10) |
                    ((i*31+1)&1023) | ((i&3)<<30);
      std::memcpy(in.data()+1+i*4,&word,4);
      xr10_to_rgba8(word,ref.data()+3+i*4);
    }
    xr10_row(in.data()+1,out.data()+3,width);
    assert(out==ref);
  }
  constexpr uint32_t w=1170,h=2532;
  std::vector<uint8_t> in(w*h*4),out(in.size());
  for (size_t i=0;i<in.size();++i) in[i]=(i*71+i/7)&255;
  auto bench=[&](bool vectorized){
    auto start=std::chrono::steady_clock::now();
    for (int n=0;n<40;++n) {
      for (uint32_t y=0;y<h;++y) {
        auto src=in.data()+y*w*4; auto dst=out.data()+y*w*4;
        if (vectorized) xr10_row(src,dst,w);
        else for (uint32_t x=0;x<w;++x) {
          uint32_t word; std::memcpy(&word,src+4*x,4);
          xr10_to_rgba8(word,dst+4*x);
        }
      }
      asm volatile("" : : "r"(out.data()) : "memory");
    }
    return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/40;
  };
  double scalar=bench(false), row=bench(true);
  std::printf("XR10 exact row conversion OK; %ux%u: scalar %.3f ms, row %.3f ms (%.2fx)\n",w,h,scalar,row,scalar/row);
}
