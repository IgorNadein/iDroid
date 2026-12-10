#include "../../kernel/scanout_pixel.h"
#include <cassert>
#include <cstdio>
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
  puts("XR10 scanout: 1024 channel codes and packed RGB order OK");
}
