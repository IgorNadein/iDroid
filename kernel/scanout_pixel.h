// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstdint>
#include <cstring>
#ifdef __aarch64__
#include <arm_neon.h>
#endif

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

#ifdef __aarch64__
// Four pixels, each lane an opaque little-endian RGBA8 word. Unsigned
// saturating subtraction and rounded shift implement xr10_channel exactly.
inline uint32x4_t xr10_rgba4(uint32x4_t words) {
  const auto mask = vdupq_n_u32(1023);
  const auto black = vdupq_n_u32(384);
  const auto white = vdupq_n_u32(255);
  auto channel = [&](uint32x4_t v) {
    return vminq_u32(vrshrq_n_u32(vqsubq_u32(vandq_u32(v, mask), black), 1), white);
  };
  auto r = channel(vshrq_n_u32(words, 20));
  auto g = channel(vshrq_n_u32(words, 10));
  auto b = channel(words);
  return vorrq_u32(vorrq_u32(r, vshlq_n_u32(g, 8)),
                   vorrq_u32(vshlq_n_u32(b, 16), vdupq_n_u32(0xff000000)));
}
#endif

// Row conversion is shared by the panel and native regression/benchmark.
inline void xr10_row(const uint8_t* src, uint8_t* dst, uint32_t width) {
  uint32_t x = 0;
#ifdef __aarch64__
  for (; x + 4 <= width; x += 4, src += 16, dst += 16) {
    uint32x4_t words;
    std::memcpy(&words, src, sizeof words);
    auto rgba = xr10_rgba4(words);
    std::memcpy(dst, &rgba, sizeof rgba);
  }
#endif
  for (; x < width; ++x, src += 4, dst += 4) {
    uint32_t word;
    std::memcpy(&word, src, 4);
    xr10_to_rgba8(word, dst);
  }
}
}
