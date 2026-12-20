#pragma once
#include <vector>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace cir::calib {

struct BlendOptions {
  // Weight = (distance_to_edge ^ power)
  float power = 1.0f;
  // Small blur to smooth seams (in pixels)
  float blur_sigma = 0.0f;
  // Optional per-channel priority multipliers (size == masks count).
  std::vector<float> priorities;
};

#if CIR_CALIB_HAS_OPENCV
// coverageMasks: CV_8U 0/255, same size, in canvas space
// returns: weight masks CV_16U (0..65535), same size, normalized so sum(weights)=65535 where covered by >=1
std::vector<cv::Mat> GenerateBlendWeights(const std::vector<cv::Mat>& coverageMasks, const BlendOptions& opt = {});
#endif

} // namespace cir::calib
