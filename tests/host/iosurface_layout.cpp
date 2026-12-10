// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../kernel/iosurface_layout.h"
#include <cassert>
#include <cstdio>
using namespace idroid::iosurface;

int main() {
  Props p{};
  p.width=35; p.height=33; p.plane_count=1;
  p.planes[0]={35,33,0,0,0,2048,16,16};
  assert(derive_layout(p));
  assert(p.planes[0].bytes_per_row==6144 && p.planes[0].size==18432);
  assert(p.alloc_size==32768);
  for (auto [format, bytes] : {std::pair{0x52476841u,8u}, {0x52476641u,16u},
                               {0x32433066u,8u}, {0x4c303068u,2u}}) {
    p={}; p.width=65; p.height=33; p.pixel_format=format;
    assert(derive_layout(p));
    assert(p.bytes_per_element==bytes && p.bytes_per_row>=65*bytes);
    assert(p.alloc_size>=p.bytes_per_row*33);
  }
  p={}; p.width=35; p.height=33; p.pixel_format=0x34323076;
  assert(derive_layout(p) && p.plane_count==2);
  assert(p.planes[1].width==18 && p.planes[1].height==17);
  assert(p.planes[1].offset>=p.planes[0].size);
  assert(p.alloc_size>=p.planes[1].offset+p.planes[1].size);
  // Two explicit full-resolution XR color/alpha planes, different strides.
  p={}; p.width=35; p.height=33; p.plane_count=2;
  p.planes[0]={35,33,0,256,0,4,1,1};
  p.planes[1]={35,33,0,64,0,1,1,1};
  assert(derive_layout(p));
  assert(p.planes[0].size==8448 && p.planes[1].offset==8448);
  assert(p.planes[1].size==2112 && p.alloc_size==16384);
  // Explicit pitch, offset and allocation cannot truncate a plane.
  p={}; p.width=35; p.height=33; p.bytes_per_element=4; p.bytes_per_row=128;
  assert(!derive_layout(p));
  p={}; p.width=35; p.height=33; p.plane_count=1;
  p.planes[0]={35,33,0,256,1024,4,1,1};
  assert(!derive_layout(p));
  p={}; p.width=35; p.height=33; p.plane_count=1; p.alloc_size=4096;
  p.planes[0]={35,33,4096,256,0,4,1,1};
  assert(!derive_layout(p));
  p={}; p.width=1; p.height=1; p.plane_count=1;
  p.planes[0]={1,1,UINT64_MAX,0,0,4,1,1};
  assert(!derive_layout(p));
  p={}; p.width=UINT64_MAX; p.height=1; p.bytes_per_element=4;
  assert(!derive_layout(p));
  p={}; p.width=64; p.height=UINT64_MAX; p.bytes_per_element=4;
  assert(!derive_layout(p));
  p={}; p.width=1; p.height=1; p.alloc_size=UINT64_MAX;
  assert(!derive_layout(p));
  p={}; p.width=UINT64_MAX; p.height=1; p.pixel_format=0x34323076;
  assert(!derive_layout(p));
  p={}; p.plane_count=5;
  assert(!derive_layout(p));
  puts("IOSurface layout: tiles, format sizes, odd chroma, XR planes, explicit pitch and overflow passed");
}
