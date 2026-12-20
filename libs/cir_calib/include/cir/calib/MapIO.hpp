#pragma once
#include <string>
#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV
// Save/load a CV_32FC2 UV map (projector->canvas or similar) in a tiny binary format.
// Format: uint32 w, uint32 h, then w*h pairs of float32 (u,v) in row-major.
bool SaveUVMapF32C2(const std::string& path, const cv::Mat& uv_f32c2);
bool LoadUVMapF32C2(const std::string& path, cv::Mat* out_uv_f32c2);
#endif

} // namespace cir::calib
