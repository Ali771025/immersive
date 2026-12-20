#pragma once
#include <vector>
#include <cstdint>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace cir::calib {

struct DecodeOptions {
  // Minimum normalized contrast between white and black to accept a pixel.
  float min_contrast = 0.15f; // (white-black)/255

  // Per-bit confidence threshold as fraction of contrast.
  float bit_confidence = 0.08f;

  // If true, apply small median filter to remove isolated noise in decoded codes.
  bool median_filter = true;
  int median_ksize = 3;

  // Clamp decoded coordinates to [0,width-1] / [0,height-1]
  bool clamp_to_bounds = true;
};

#if CIR_CALIB_HAS_OPENCV
struct DecodedMap {
  cv::Mat proj_x;  // CV_16U (0..projW-1)
  cv::Mat proj_y;  // CV_16U (0..projH-1)
  cv::Mat valid;   // CV_8U  (0 or 255)
};

enum class HoleFillMode {
  Inpaint = 0,
  GuidedFilter = 1,
  JointBilateral = 2
};

struct UvBuildOptions {
  HoleFillMode fill_mode = HoleFillMode::Inpaint;
  int inpaint_radius = 3;

  // Guided filter parameters (used when fill_mode == GuidedFilter)
  int guided_radius = 8;
  float guided_eps = 1e-3f;

  // Joint bilateral parameters (used when fill_mode == JointBilateral)
  int joint_diameter = 7;         // odd; 0 uses sigma_space
  float joint_sigma_color = 0.08f; // normalized 0..1
  float joint_sigma_space = 4.0f;

  // Outlier rejection
  bool run_ransac = true;
  float ransac_reproj_thresh = 3.0f;  // pixels in projector space
  float ransac_refine_thresh = 1.5f;  // second-pass tighter filter
  float spatial_consistency_px = 3.0f; // neighbor deviation threshold
  int spatial_median_ksize = 3;        // odd kernel size
};

// Decode Gray code sequences captured by camera into per-camera-pixel projector coordinates.
DecodedMap DecodeGrayCode(
  const std::vector<cv::Mat>& x_on,
  const std::vector<cv::Mat>& x_off,
  const std::vector<cv::Mat>& y_on,
  const std::vector<cv::Mat>& y_off,
  const cv::Mat& black,
  const cv::Mat& white,
  int projW,
  int projH,
  const DecodeOptions& opt = {}
);

// Build projector->canvas UV map (in [0..1]) by inverting cam->proj correspondences.
// canvasW/canvasH typically equal camera frame size.
// Returns CV_32FC2 with (u,v).
cv::Mat BuildProjToCanvasUV(
  int projW,
  int projH,
  const DecodedMap& cam2proj,
  int canvasW,
  int canvasH,
  const cv::Mat& guideGray = cv::Mat(),
  const UvBuildOptions& opt = {}
);

// Utility: downsample a mask to NxN (for drift baseline).
cv::Mat DownsampleMask(const cv::Mat& m, int w, int h);
#endif

} // namespace cir::calib
