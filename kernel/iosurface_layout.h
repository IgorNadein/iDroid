// SPDX-License-Identifier: GPL-3.0-or-later

// Based on upstream 447d7e3 (fengnanrui); checked element-row layout.
#pragma once
#include "iosurface.h"
#include "vm.h"
#include <algorithm>

namespace idroid::iosurface {

inline uint64_t layout_align(uint64_t v, uint64_t a) { return (v + a - 1) / a * a; }

// IOSurface reports dimensions in pixels, even when one element stores a tile.
inline bool layout_rows(uint64_t width, uint64_t height, uint64_t ew, uint64_t eh, uint64_t bytes,
                 uint64_t& stride, uint64_t& size) {
  if (!ew || !eh || !bytes) return false;
  const uint64_t columns = width / ew + (width % ew != 0);
  const uint64_t rows = height / eh + (height % eh != 0);
  uint64_t row_bytes;
  if (__builtin_mul_overflow(columns, bytes, &row_bytes) || row_bytes > UINT64_MAX - 63) return false;
  if (!stride) stride = layout_align(row_bytes, 64);
  if (stride < row_bytes) return false;
  uint64_t extent;
  if (__builtin_mul_overflow(rows, stride, &extent)) return false;
  if (!size) size = extent;
  return extent <= size;
}

// Fills in what the creator left out, the way IOSurface derives it.
inline bool derive_layout(Props& p) {
  if (!p.pixel_format && !p.bytes_per_element && !p.plane_count && !p.alloc_size) p.pixel_format = 0x42475241;  // BGRA
  if (!p.element_width) p.element_width = 1;
  if (!p.element_height) p.element_height = 1;
  bool biplanar = p.pixel_format == 0x34323076 || p.pixel_format == 0x34323066 ||  // 420v 420f
                  p.pixel_format == 0x78343230 || p.pixel_format == 0x78663230;    // x420 xf20
  if (biplanar && !p.plane_count) {
    bool ten = (p.pixel_format >> 24) == 'x';
    p.plane_count = 2;
    p.planes[0] = {p.width, p.height, 0, 0, 0, static_cast<uint16_t>(ten ? 2 : 1), 1, 1};
    p.planes[1] = {p.width / 2 + p.width % 2, p.height / 2 + p.height % 2, 0, 0, 0, static_cast<uint16_t>(ten ? 4 : 2), 1, 1};
  }
  if (p.plane_count > 4) return false;
  if (p.plane_count) {
    uint64_t at = 0;
    for (uint32_t i = 0; i < p.plane_count; ++i) {
      Plane& pl = p.planes[i];
      if (!pl.element_width) pl.element_width = 1;
      if (!pl.element_height) pl.element_height = 1;
      if (!pl.bytes_per_element) pl.bytes_per_element = 1;
      if (!layout_rows(pl.width, pl.height, pl.element_width, pl.element_height, pl.bytes_per_element,
                       pl.bytes_per_row, pl.size)) return false;
      if (!pl.offset && i) pl.offset = layout_align(at, 64);
      if (pl.offset > (1ull << 31) || pl.size > (1ull << 31) - pl.offset) return false;
      at = std::max(at, pl.offset + pl.size);
    }
    if (!p.alloc_size) p.alloc_size = at;
    if (p.alloc_size < at) return false;
    if (!p.bytes_per_row) p.bytes_per_row = p.planes[0].bytes_per_row;
    if (!p.bytes_per_element) p.bytes_per_element = p.planes[0].bytes_per_element;
  } else {
    if (!p.bytes_per_element) {
      switch (p.pixel_format) {
        case 0x4c303038: case 0x41303038: p.bytes_per_element = 1; break;  // L008 A008
        case 0x4c303068: case 0x4c303136: case 0x32433038: p.bytes_per_element = 2; break;  // L00h L016 2C08
        case 0x32433066: case 0x52476841: p.bytes_per_element = 8; break;  // 2C0f RGhA
        case 0x52476641: p.bytes_per_element = 16; break;  // RGfA
        default: p.bytes_per_element = 4;
      }
    }
    if (!layout_rows(p.width, p.height, p.element_width, p.element_height, p.bytes_per_element,
                     p.bytes_per_row, p.alloc_size)) return false;
  }
  if (!p.alloc_size) p.alloc_size = vm::kPage;
  if (p.alloc_size > (1ull << 31)) return false;
  p.alloc_size = vm::round_up(p.alloc_size);
  return true;
}

}  // namespace idroid::iosurface
