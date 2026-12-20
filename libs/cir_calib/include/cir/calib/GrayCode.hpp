#pragma once
#include <vector>
#include <cstdint>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace cir::calib {

// Returns number of bits required to encode [0..n-1]
int GrayBitsFor(int n);

// Convert integer to Gray code.
inline uint32_t ToGray(uint32_t x) { return x ^ (x >> 1); }

// Convert Gray code to binary.
uint32_t GrayToBinary(uint32_t g);

#if CIR_CALIB_HAS_OPENCV
// 8-bit patterns (0 or 255) in projector space.
cv::Mat MakeGrayCodePatternX(int width, int height, int bit, bool inverted=false);
cv::Mat MakeGrayCodePatternY(int width, int height, int bit, bool inverted=false);

cv::Mat MakeSolid(int width, int height, uint8_t value);
#endif

} // namespace cir::calib
