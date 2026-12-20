#pragma once
#include <array>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace cir::calib {

struct ColorMatrix3x3 {
  // row-major
  std::array<float,9> M = {1,0,0, 0,1,0, 0,0,1};
  std::array<float,3> offset = {0,0,0};
  bool enabled = false;
};

#if CIR_CALIB_HAS_OPENCV
// Estimate correction matrix C such that A_cur * C ~= A_ref,
// where A_* columns are mean camera RGB response for projector basis (R,G,B).
ColorMatrix3x3 EstimateColorCorrection(
  const cv::Mat& ref_R, const cv::Mat& ref_G, const cv::Mat& ref_B,
  const cv::Mat& cur_R, const cv::Mat& cur_G, const cv::Mat& cur_B,
  const cv::Mat& validMask
);
#endif

} // namespace cir::calib
