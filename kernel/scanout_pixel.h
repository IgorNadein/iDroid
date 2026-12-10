#pragma once
#include <cstdint>

namespace idroid::hostlink {
// XR10: nominal SDR range [384, 894] maps to [0, 255].
// Clamp extended-range values for the opaque 8-bit panel protocol.
constexpr uint8_t xr10_channel(uint32_t code) {
  return code <= 384 ? 0 : code >= 894 ? 255 : (code - 384 + 1) / 2;
}
constexpr void xr10_to_rgba8(uint32_t word, uint8_t* out) {
  out[0] = xr10_channel((word >> 20) & 1023);
  out[1] = xr10_channel((word >> 10) & 1023);
  out[2] = xr10_channel(word & 1023);
  out[3] = 255;
}
}
