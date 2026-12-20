#pragma once
#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif
#include <string>

namespace cir::calib {

struct DriftDetectOptions {
  int baseline_size = 64;     // output size (baseline_size x baseline_size)
  bool use_otsu = true;       // threshold method
  int manual_threshold = 128; // if use_otsu=false
};

// Compute a downsampled binary baseline from a grayscale camera frame.
// Output is CV_8U with values 0 or 255 and size baseline_size x baseline_size.
#if CIR_CALIB_HAS_OPENCV
cv::Mat ComputeDriftBaselineBinary(const cv::Mat& gray_u8, const DriftDetectOptions& opt);

// Percent error (0..100) between two baselines.
double DriftErrorPercent(const cv::Mat& baseline_a, const cv::Mat& baseline_b);

// Save/Load baseline to a tiny binary file.
// Format: uint32_t w, uint32_t h, then w*h bytes (0..255).
bool SaveBaselineFile(const std::string& path, const cv::Mat& baseline_u8);
bool LoadBaselineFile(const std::string& path, cv::Mat* out_baseline_u8);
#endif

} // namespace cir::calib
