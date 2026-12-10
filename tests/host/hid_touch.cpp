// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../kernel/hid_touch.h"
#include <cassert>
#include <cstdio>
using namespace idroid::hid_touch;

int main() {
  std::array<Contact, 5> fingers{};
  auto report = [&](unsigned f, unsigned phase, float x, float y) {
    return build(fingers,f,phase,x,y,123,456,.03f,.014f);
  };
  auto r=report(0,0,.5f,.999f);
  assert(r.count==2);
  assert(r.elements[0].h.options & kCollection);
  assert(r.elements[0].e.options & kCollection);
  assert(r.elements[0].e.options & kOptIntegrated);
  assert(r.elements[0].e.child_event_mask == (kRange|kTouch|kIdentity|kFromEdgeTip));
  assert(r.elements[1].e.event_mask == r.elements[0].e.child_event_mask);
  assert(r.elements[1].e.identity==2);
  assert(r.elements[1].h.timestamp==123 && r.elements[1].h.sender==456);
  assert(report(0,0,.5f,.8f).count==0);
  r=report(0,1,.5f,.75f);
  assert(r.elements[1].e.event_mask==kPosition && r.elements[1].e.identity==2);
  r=report(1,0,.4f,.4f);
  assert(r.count==3 && r.elements[1].e.event_mask==0);
  assert(r.elements[2].e.event_mask==(kRange|kTouch|kIdentity));
  r=report(0,2,.5f,.3f);
  assert(r.count==3 && !(r.elements[1].e.options & kOptTouch));
  assert(r.elements[0].e.options & kOptTouch);
  assert(r.elements[2].e.options & kOptTouch);
  r=report(1,2,.4f,.4f);
  assert(r.count==2 && !(r.elements[0].e.options & kOptTouch));
  assert(report(1,1,.4f,.4f).count==0);
  assert(report(5,0,.4f,.4f).count==0);
  assert(report(0,0,NAN,.4f).count==0);
  puts("HID collection: edge, identity, multitouch, release and invalid input passed");
}
