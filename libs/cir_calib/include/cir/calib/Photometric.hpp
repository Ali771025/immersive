#pragma once
#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace cir::calib {

struct GainOptions {
  float gain_min = 0.6f;
  float gain_max = 1.4f;
};

#if CIR_CALIB_HAS_OPENCV
// intensity_*: CV_32F grayscale in [0..1], same size
// validMask: CV_8U (0/255)
// output: CV_16U gain UNORM where 0..65535 maps to [gain_min..gain_max]
cv::Mat ComputeGainMapUNorm16(
  const cv::Mat& intensity_ref,
  const cv::Mat& intensity_cur,
  const cv::Mat& validMask,
  const GainOptions& opt
);

// Convert UNORM16 gain map to float gain for runtime validation (optional).
cv::Mat GainUNorm16ToFloat(const cv::Mat& gain_u16, const GainOptions& opt);
#endif

} // namespace cir::calib
