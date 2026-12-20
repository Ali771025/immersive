#include <cir/calib/GrayCode.hpp>
#include <cmath>
#include <stdexcept>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
#endif

namespace cir::calib {

int GrayBitsFor(int n) {
  if (n <= 1) return 1;
  int bits = 0;
  int v = n - 1;
  while (v > 0) { ++bits; v >>= 1; }
  return bits;
}

uint32_t GrayToBinary(uint32_t g) {
  // standard iterative xor
  uint32_t b = 0;
  for (; g; g >>= 1) b ^= g;
  return b;
}

#if CIR_CALIB_HAS_OPENCV
static cv::Mat makePattern(int width, int height, bool xAxis, int bit, bool inverted) {
  if (width <= 0 || height <= 0) throw std::runtime_error("invalid pattern size");
  cv::Mat img(height, width, CV_8UC1);
  for (int y=0; y<height; ++y) {
    uint8_t* row = img.ptr<uint8_t>(y);
    for (int x=0; x<width; ++x) {
      uint32_t idx = xAxis ? (uint32_t)x : (uint32_t)y;
      uint32_t g = ToGray(idx);
      int b = (g >> bit) & 1u;
      uint8_t v = b ? 255 : 0;
      if (inverted) v = 255 - v;
      row[x] = v;
    }
  }
  return img;
}

cv::Mat MakeGrayCodePatternX(int width, int height, int bit, bool inverted) {
  return makePattern(width, height, true, bit, inverted);
}

cv::Mat MakeGrayCodePatternY(int width, int height, int bit, bool inverted) {
  return makePattern(width, height, false, bit, inverted);
}

cv::Mat MakeSolid(int width, int height, uint8_t value) {
  cv::Mat img(height, width, CV_8UC1);
  img.setTo(cv::Scalar(value));
  return img;
}
#endif

} // namespace cir::calib
