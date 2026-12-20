#include <cir/calib/ColorCalib.hpp>
#include <stdexcept>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
#endif

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV
static cv::Vec3f meanRgbInMask(const cv::Mat& img, const cv::Mat& mask) {
  CV_Assert(img.type() == CV_8UC3 || img.type()==CV_8UC4);
  cv::Mat bgr;
  if (img.type() == CV_8UC4) cv::cvtColor(img, bgr, cv::COLOR_RGBA2BGR);
  else bgr = img;

  cv::Scalar m = cv::mean(bgr, mask);
  // OpenCV mean returns BGR
  return cv::Vec3f((float)m[2], (float)m[1], (float)m[0]) / 255.0f;
}

ColorMatrix3x3 EstimateColorCorrection(
  const cv::Mat& ref_R, const cv::Mat& ref_G, const cv::Mat& ref_B,
  const cv::Mat& cur_R, const cv::Mat& cur_G, const cv::Mat& cur_B,
  const cv::Mat& validMask
) {
  if (validMask.empty()) throw std::runtime_error("validMask empty");

  const cv::Vec3f r_ref = meanRgbInMask(ref_R, validMask);
  const cv::Vec3f g_ref = meanRgbInMask(ref_G, validMask);
  const cv::Vec3f b_ref = meanRgbInMask(ref_B, validMask);

  const cv::Vec3f r_cur = meanRgbInMask(cur_R, validMask);
  const cv::Vec3f g_cur = meanRgbInMask(cur_G, validMask);
  const cv::Vec3f b_cur = meanRgbInMask(cur_B, validMask);

  cv::Matx33f Aref(r_ref[0], g_ref[0], b_ref[0],
                   r_ref[1], g_ref[1], b_ref[1],
                   r_ref[2], g_ref[2], b_ref[2]);

  cv::Matx33f Acur(r_cur[0], g_cur[0], b_cur[0],
                   r_cur[1], g_cur[1], b_cur[1],
                   r_cur[2], g_cur[2], b_cur[2]);

  float det = cv::determinant(Acur);
  ColorMatrix3x3 out;
  if (std::abs(det) < 1e-6f) {
    out.enabled = false;
    return out;
  }

  cv::Matx33f C = Acur.inv() * Aref;

  out.enabled = true;
  out.M = { C(0,0), C(0,1), C(0,2),
            C(1,0), C(1,1), C(1,2),
            C(2,0), C(2,1), C(2,2) };
  out.offset = {0,0,0};
  return out;
}
#endif

} // namespace cir::calib
