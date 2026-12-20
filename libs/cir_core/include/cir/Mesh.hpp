#pragma once
#include <cstddef>
#include <vector>
#include <cstdint>

namespace cir {

// Coordinate conventions used by calibration_ir (Phase 4/5):
// - Mesh grid indices: y=0 is TOP row, y=grid_h-1 is BOTTOM row.
// - OpenGL NDC: x=-1 left .. +1 right, y=+1 top .. -1 bottom.
// - Texture UV stored as TOP-LEFT origin: u=0 left..1 right, v=0 top..1 bottom.
//   This matches typical image/video memory layout (first row is top).
//
// Therefore:
// - Default mesh uses pos_y = 1 - 2*t (t from 0 top to 1 bottom).
// - Default mesh uses uv.v = t (top-to-bottom).

struct MeshVertex {
  float pos_x = 0.0f; // NDC [-1..1]
  float pos_y = 0.0f; // NDC [+1..-1] (top..bottom)
  float u = 0.0f;     // [0..1]
  float v = 0.0f;     // [0..1] (0 top)
};

struct Mesh {
  int grid_w = 0;
  int grid_h = 0;
  std::vector<MeshVertex> vertices;

  bool Valid() const {
    return grid_w > 1 && grid_h > 1 &&
           vertices.size() == static_cast<std::size_t>(grid_w) * static_cast<std::size_t>(grid_h);
  }
};

inline std::vector<uint32_t> BuildGridIndices(int gridW, int gridH) {
  // Two triangles per cell.
  std::vector<uint32_t> idx;
  idx.reserve((gridW - 1) * (gridH - 1) * 6);
  for (int y = 0; y < gridH - 1; ++y) {
    for (int x = 0; x < gridW - 1; ++x) {
      uint32_t i0 = (uint32_t)(y * gridW + x);
      uint32_t i1 = (uint32_t)(y * gridW + (x + 1));
      uint32_t i2 = (uint32_t)((y + 1) * gridW + x);
      uint32_t i3 = (uint32_t)((y + 1) * gridW + (x + 1));
      idx.push_back(i0); idx.push_back(i2); idx.push_back(i1);
      idx.push_back(i1); idx.push_back(i2); idx.push_back(i3);
    }
  }
  return idx;
}

inline int VertexIndex(int x, int y, int gridW) { return y*gridW + x; }

} // namespace cir
