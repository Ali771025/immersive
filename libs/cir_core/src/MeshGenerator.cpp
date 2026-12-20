#include "cir/MeshGenerator.hpp"
#include "cir/MeshIO.hpp"
#include <cmath>
#include <algorithm>
#include <stdexcept>

namespace cir {

static inline double DegToRad(double d) { return d * M_PI / 180.0; }
static inline float Clamp01(float x) { return std::max(0.0f, std::min(1.0f, x)); }

Mesh MeshGenerator::GenerateDefault(const Project& proj, const Channel& ch) {
  Mesh mesh;
  mesh.grid_w = ch.mesh.grid_w;
  mesh.grid_h = ch.mesh.grid_h;
  if (mesh.grid_w < 2 || mesh.grid_h < 2) {
    throw std::runtime_error("MeshGenerator: grid too small");
  }
  mesh.vertices.resize((size_t)mesh.grid_w * (size_t)mesh.grid_h);

  const double fovX = std::max(1e-6, proj.content.fov_x_deg);
  const double fovY = std::max(1e-6, proj.content.fov_y_deg);
  const double tanHalfFovX = std::tan(DegToRad(fovX) * 0.5);
  const double tanHalfFovY = std::tan(DegToRad(fovY) * 0.5);

  double outHorizDeg = fovX;
  double outVertDeg  = fovY;

  if (proj.surface.type == SurfaceType::Cylinder) {
    if (proj.surface.curved_axis == "vertical") {
      outHorizDeg = fovX;
      outVertDeg  = std::max(1e-6, proj.surface.arc_deg);
    } else {
      outHorizDeg = std::max(1e-6, proj.surface.arc_deg);
      outVertDeg  = fovY;
    }
  } else if (proj.surface.type == SurfaceType::Spherical || proj.surface.type == SurfaceType::Dome) {
    outHorizDeg = std::max(1e-6, proj.surface.azimuth_deg);
    outVertDeg  = std::max(1e-6, proj.surface.elevation_deg);
  }

  const double halfOutHoriz = DegToRad(outHorizDeg) * 0.5;
  const double halfOutVert  = DegToRad(outVertDeg) * 0.5;

  for (int y = 0; y < mesh.grid_h; ++y) {
    for (int x = 0; x < mesh.grid_w; ++x) {
      float s = (float)x / (float)(mesh.grid_w - 1);    // 0 left..1 right
      float t = (float)y / (float)(mesh.grid_h - 1);    // 0 top..1 bottom

      MeshVertex v{};
      v.pos_x = 2.0f * s - 1.0f;        // -1..+1
      v.pos_y = 1.0f - 2.0f * t;        // +1..-1 (top..bottom)

      if (proj.surface.type == SurfaceType::Flat) {
        v.u = s;
        v.v = t;
      } else {
        // Analytic "starter" mapping for curved surfaces:
        // output space expressed as angles (theta,phi), mapped to input perspective uv.
        const double theta = ((double)s - 0.5) * (2.0 * halfOutHoriz);
        double phi;
        if (proj.surface.type == SurfaceType::Dome) {
          const double phiTop = -DegToRad(outVertDeg);
          phi = phiTop + (0.0 - phiTop) * (double)t;
        } else {
          phi = ((double)t - 0.5) * (2.0 * halfOutVert);
        }

        const double cosTheta = std::cos(theta);
        const double xg = std::tan(theta);
        const double yg = std::tan(phi) / std::max(1e-6, cosTheta);

        const double u = (xg / tanHalfFovX + 1.0) * 0.5;
        const double w = (yg / tanHalfFovY + 1.0) * 0.5;

        v.u = Clamp01((float)u);
        v.v = Clamp01((float)w);
      }

      mesh.vertices[(size_t)y * (size_t)mesh.grid_w + (size_t)x] = v;
    }
  }

  return mesh;
}

Mesh MeshGenerator::GenerateAndSaveDefault(const std::filesystem::path& projectDir,
                                          const Project& proj,
                                          const Channel& ch) {
  auto mesh = GenerateDefault(proj, ch);
  std::filesystem::path meshPath = projectDir / ch.mesh.path;
  MeshIO::Save(meshPath, mesh);
  return mesh;
}

} // namespace cir
