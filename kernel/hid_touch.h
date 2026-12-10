// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace idroid::hid_touch {

// Wire layout used by the guest IOHIDEventService queue.
struct EventHeader {
  uint64_t timestamp, sender;
  uint32_t options, attribute_length, event_count;
} __attribute__((packed));

struct DigitizerData {  // IOHIDDigitizerEventData, 160 bytes
  uint32_t size, type, options;
  uint8_t depth, reserved[3];
  double x, y, z;  // 0..1 across the surface
  uint32_t transducer_index, transducer_type, identity, event_mask, child_event_mask, button_mask;
  double tip_pressure, barrel_pressure, twist;
  uint32_t orientation_type, pad;
  double quality, density, irregularity, major_radius, minor_radius, accuracy;
  uint32_t generation, will_update_mask, did_update_mask, pad2;
};
static_assert(sizeof(DigitizerData) == 160);

inline constexpr uint32_t kAbsolute = 1, kCollection = 2;
inline constexpr uint32_t kRange = 1, kTouch = 2, kPosition = 4, kIdentity = 1u << 5;
inline constexpr uint32_t kFromEdgeTip = 1u << 11;
inline constexpr uint32_t kOptRange = 1u << 16, kOptTouch = 1u << 17, kOptIntegrated = 1u << 19;

struct Element {
  EventHeader h;
  DigitizerData e;
} __attribute__((packed));
static_assert(sizeof(Element) == 188);

struct Contact {
  bool down = false;
  float x = 0, y = 0;
  bool from_edge = false;
};

struct Report {
  std::array<Element, 6> elements{};
  uint32_t count = 0;
};

// Build a digitizer collection with contact state, not synthetic Home actions.
// Caller commits the state only after successfully publishing the report.
inline Report build(std::array<Contact, 5>& fingers, uint32_t finger, uint32_t phase,
                    float x, float y, uint64_t stamp, uint64_t sender,
                    float rim_x, float rim_y) {
  Report report;
  if (finger >= fingers.size() || phase > 2 || !std::isfinite(x) || !std::isfinite(y))
    return report;
  auto& f = fingers[finger];
  if ((phase == 0) == f.down) return report;
  f.down = phase != 2;
  f.x = std::clamp(x, 0.f, 1.f);
  f.y = std::clamp(y, 0.f, 1.f);
  if (phase == 0)
    f.from_edge = f.x < rim_x || f.x > 1-rim_x || f.y < rim_y || f.y > 1-rim_y;
  uint32_t change = phase == 1 ? kPosition : kRange | kTouch | kIdentity;
  // Retain the origin flag through every sample, including the lift. UIKit
  // reads it after the contact has travelled beyond the edge.
  if (f.from_edge) change |= kFromEdgeTip;
  bool any = false;
  for (const auto& g : fingers) any |= g.down;
  EventHeader head{};
  head.timestamp = stamp;
  head.sender = sender;
  head.options = kAbsolute | (any ? kOptRange | kOptTouch : 0);
  DigitizerData hand{};
  hand.size = sizeof hand;
  hand.type = 11;
  hand.options = head.options | kCollection | kOptIntegrated;
  hand.x = f.x;
  hand.y = f.y;
  hand.transducer_type = 3;
  hand.event_mask = change & ~kFromEdgeTip;
  uint32_t n = 1;
  for (uint32_t k = 0; k < fingers.size(); ++k) {
    const auto& g = fingers[k];
    if (!g.down && k != finger) continue;
    DigitizerData e{};
    e.size = sizeof e;
    e.type = 11;
    e.options = kAbsolute | (g.down ? kOptRange | kOptTouch : 0);
    e.depth = 1;
    e.x = g.x;
    e.y = g.y;
    e.transducer_index = k + 1;
    e.transducer_type = 2;
    e.identity = k + 2;
    e.event_mask = k == finger ? change : (g.from_edge ? kFromEdgeTip : 0);
    e.orientation_type = 2;
    e.quality = e.density = e.irregularity = 1.0;
    e.major_radius = e.minor_radius = 5.0;
    hand.child_event_mask |= e.event_mask;
    report.elements[n].h = head;
    report.elements[n].h.options = e.options;
    report.elements[n++].e = e;
  }
  report.elements[0].h = head;
  report.elements[0].h.options |= kCollection;
  report.elements[0].e = hand;
  for (uint32_t k = 0; k < n; ++k) report.elements[k].h.event_count = n;
  report.count = n;
  if (phase == 2) f.from_edge = false;
  return report;
}

}  // namespace idroid::hid_touch
