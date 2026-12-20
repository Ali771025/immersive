#include <cir/calib/Photometric.hpp>
#include <algorithm>
#include <stdexcept>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
#endif

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV
cv::Mat ComputeGainMapUNorm16(
  const cv::Mat& intensity_ref,
  const cv::Mat& intensity_cur,
  const cv::Mat& validMask,
  const GainOptions& opt
) {
  if (intensity_ref.empty() || intensity_cur.empty() || validMask.empty())
    throw std::runtime_error("gain inputs empty");
  if (intensity_ref.size() != intensity_cur.size() || intensity_ref.size() != validMask.size())
    throw std::runtime_error("gain size mismatch");
  if (intensity_ref.type() != CV_32F || intensity_cur.type() != CV_32F || validMask.type() != CV_8U)
    throw std::runtime_error("gain types mismatch");

  const int H = intensity_ref.rows;
  const int W = intensity_ref.cols;

  cv::Mat out(H, W, CV_16U, cv::Scalar(0));
  for (int y=0;y<H;++y) {
    const float* pr = intensity_ref.ptr<float>(y);
    const float* pc = intensity_cur.ptr<float>(y);
    const uint8_t* pm = validMask.ptr<uint8_t>(y);
    uint16_t* po = out.ptr<uint16_t>(y);

    for (int x=0;x<W;++x) {
      if (pm[x] == 0) { po[x] = 0; continue; }
      float cur = std::max(1e-4f, pc[x]);
      float ref = std::max(1e-4f, pr[x]);
      float g = ref / cur;
      g = std::max(opt.gain_min, std::min(opt.gain_max, g));

      float t = (g - opt.gain_min) / std::max(1e-6f, (opt.gain_max - opt.gain_min));
      t = std::max(0.0f, std::min(1.0f, t));
      po[x] = (uint16_t)std::lround(t * 65535.0f);
    }
  }
  return out;
}

cv::Mat GainUNorm16ToFloat(const cv::Mat& gain_u16, const GainOptions& opt) {
  if (gain_u16.empty() || gain_u16.type()!=CV_16U) throw std::runtime_error("gain_u16 invalid");
  cv::Mat out(gain_u16.size(), CV_32F, cv::Scalar(1.0f));
  const int H = gain_u16.rows;
  const int W = gain_u16.cols;
  for (int y=0;y<H;++y) {
    const uint16_t* p = gain_u16.ptr<uint16_t>(y);
    float* o = out.ptr<float>(y);
    for (int x=0;x<W;++x) {
      float t = (float)p[x] / 65535.0f;
      o[x] = opt.gain_min + t * (opt.gain_max - opt.gain_min);
    }
  }
  return out;
}
#endif

} // namespace cir::calib
