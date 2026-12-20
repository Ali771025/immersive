#pragma once
#include <string>
#include <vector>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <ctime>
#include <cstdio>

namespace cir {

inline std::string NowUtcIso8601() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
    tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
    tm.tm_hour, tm.tm_min, tm.tm_sec);
  return std::string(buf);
}

enum class SurfaceType : int {
  Flat = 0,
  Cylinder = 1,
  Spherical = 2,
  Dome = 3
};

inline std::string ToString(SurfaceType t) {
  switch (t) {
    case SurfaceType::Flat: return "flat";
    case SurfaceType::Cylinder: return "cylinder";
    case SurfaceType::Spherical: return "spherical";
    case SurfaceType::Dome: return "dome";
    default: return "flat";
  }
}

inline SurfaceType SurfaceTypeFromString(const std::string& s) {
  if (s == "flat") return SurfaceType::Flat;
  if (s == "cylinder") return SurfaceType::Cylinder;
  if (s == "spherical") return SurfaceType::Spherical;
  if (s == "dome") return SurfaceType::Dome;

  // aliases
  if (s == "curve" || s == "curved" || s == "cylindrical") return SurfaceType::Cylinder;
  if (s == "double_curved" || s == "sphere" || s == "spherical_segment") return SurfaceType::Spherical;

  return SurfaceType::Flat;
}
struct ChannelOutput {
  int width  = 1920;
  int height = 1080;
  int refresh_hz = 60;
  int screen_index = -1;  // ✅ از قبل وجود دارد!
  bool fullscreen = false;
};


struct Surface {
  SurfaceType type = SurfaceType::Flat;

  // Flat
  double width_m  = 3.0;
  double height_m = 1.8;

  // Cylinder / Spherical
  double radius_m = 2.5;

  // Cylinder
  double arc_deg = 160.0;                 // horizontal angular coverage
  std::string curved_axis = "horizontal"; // future use

  // Spherical
  double azimuth_deg   = 160.0;           // horizontal angular coverage
  double elevation_deg = 60.0;            // vertical angular coverage

  std::string notes;
};

struct ContentModel {
  std::string mapping = "perspective_to_surface";
  double fov_x_deg = 160.0;
  double fov_y_deg = 60.0;
};

struct OutputInfo {
  int width = 1920;
  int height = 1080;
  int refresh_hz = 60;

  // Phase 8: Multi-output binding. If screen_index >= 0, runtime can auto-place
  // the channel window on that QScreen index.
  int screen_index = -1;

  // If true, runtime should show this channel full-screen on its bound screen.
  bool fullscreen = false;
};

struct MeshInfo {
  std::string format = "pos_uv";
  int grid_w = 32;
  int grid_h = 18;
  std::string path; // relative to project dir
};

struct ContentAdaptiveBlend {
  // Optional content-aware weighting (e.g., edge/contrast or ML confidence maps).
  bool enabled = false;
  std::string mode = "contrast";
  std::string map_path;   // relative to project dir
  float strength = 1.0f;  // 0 disables modulation, 1 keeps map as-is.
};

struct BlendInfo {
  std::string path;   // relative
  float gamma = 1.0f; // pow(mask, gamma)

  // Blend mode:
  // "simple"    : single ramp (legacy)
  // "multiband" : low/high frequency split with wider low-band weights
  // "poisson"   : gradient-domain smoothing near seams (heavier)
  std::string mode = "simple";
  // Multi-band parameters (used when mode == "multiband")
  float mb_low_lod = 1.5f;        // Sample input/mask at this mip level for low band
  float mb_high_sharpness = 2.0f; // Exponent for high-band weights (sharper than gamma)
  // Gradient-domain (used when mode == "poisson")
  float poisson_mix = 0.0f;       // 0 = off, small (e.g., 0.15) enables light smoothing

  // Optional content-adaptive weighting.
  ContentAdaptiveBlend adaptive{};
};

struct BlackLevelInfo {
  std::string mask_path; // relative, optional
  float lift = 0.0f;     // additive lift 0.. (small)
  std::string map_path;  // relative, optional black map for spatial compensation
  float gamma = 1.0f;    // curve applied to map; 1=linear
  float rolloff = 0.0f;  // softens compensation in highlights (0 disables)
};
struct PhotometricInfo {
  bool enabled = false;

  // Gain map stored in output space (projector space). Recommended: 16-bit grayscale PNG.
  // The texture is interpreted as UNORM in [0..1] which is then mapped to [gain_min..gain_max].
  std::string gain_path; // relative to project dir
  float gain_min = 0.6f;
  float gain_max = 1.4f;
};

struct ColorCorrectionInfo {
  bool enabled = false;

  // 3x3 matrix (row-major) applied to linear RGB in shader: c = M*c + offset.
  std::array<float, 9> M = {1,0,0, 0,1,0, 0,0,1};
  std::array<float, 3> offset = {0,0,0};

  // Optional LUT path (future extension).
  std::string lut_path;
  // Optional per-channel 3D LUT for precise matching.
  std::string lut3d_path;
  int lut3d_size = 33; // cube edge length if LUT is embedded/binary; advisory when file is text
};

struct StructuredLightInfo {
  // Baseline file for drift detection (downsampled).
  std::string baseline_path; // relative (optional)
  float drift_threshold = 2.0f;
};


struct Vec2f {
  float x = 0.0f;
  float y = 0.0f;
};

// Cubic Bezier path in normalized output space (0..1, top-left origin).
// Anchor p has two handles:
// - handle_in  : influences the incoming segment (prev -> p)
// - handle_out : influences the outgoing segment (p -> next)
// Handles are stored as absolute positions in the same normalized space.
struct BezierAnchor {
  Vec2f p;
  Vec2f handle_in;
  Vec2f handle_out;
};

struct BezierPath {
  bool closed = true;
  std::vector<BezierAnchor> anchors;
};

struct CoverageShape {
  // If disabled or empty anchors: treated as full-rect coverage.
  bool enabled = false;
  BezierPath path;
};

struct BlendGenerator {
  // Ramp width in pixels (in output resolution).
  int ramp_px = 200;

  // Curve type for ramp distance -> weight.
  // "linear" | "cosine" | "smoothstep"
  std::string curve = "smoothstep";

  // When true: in overlap areas, normalize weights so Σw=1.
  bool normalize = true;

  // Per-channel priority multiplier; lower reduces contribution in overlaps.
  float priority = 1.0f;
};

struct VideoInputInfo {
  // Per-channel input URI/path used by runtime_player.
  // Examples:
  // - /dev/video0
  // - rtsp://...
  // - /path/to/file.mp4
  // If empty, runtime falls back to the global source URI from the Video dock.
  std::string uri_or_path;
};

struct Channel {
  std::string id = "P0";
  OutputInfo output{};
  VideoInputInfo video_input{};
  MeshInfo mesh{};
  BlendInfo blend{};
  BlackLevelInfo black{};
  PhotometricInfo photo{};
  ColorCorrectionInfo color{};
  StructuredLightInfo sl{};
  CoverageShape coverage{};
  BlendGenerator blend_gen{};

};

struct Project {
  int schema_version = 2;
  std::string project_name = "untitled";
  std::string created_utc = NowUtcIso8601();
  std::string modified_utc = NowUtcIso8601();

  Surface surface{};
  ContentModel content{};
  std::optional<float> preview_horizontal_overlap;
  std::vector<Channel> channels{};
};

} // namespace cir
