#include <cir/calib/MapIO.hpp>
#include <fstream>
#include <vector>
#include <cstdint>
#include <cstring>

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV
bool SaveUVMapF32C2(const std::string& path, const cv::Mat& uv_f32c2) {
  if (uv_f32c2.empty() || uv_f32c2.type() != CV_32FC2) return false;
  const uint32_t w = (uint32_t)uv_f32c2.cols;
  const uint32_t h = (uint32_t)uv_f32c2.rows;
  std::ofstream f(path, std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(&w), sizeof(uint32_t));
  f.write(reinterpret_cast<const char*>(&h), sizeof(uint32_t));
  for (uint32_t y=0;y<h;++y) {
    const cv::Vec2f* p = uv_f32c2.ptr<cv::Vec2f>((int)y);
    f.write(reinterpret_cast<const char*>(p), (std::streamsize)(w * sizeof(cv::Vec2f)));
  }
  return true;
}

bool LoadUVMapF32C2(const std::string& path, cv::Mat* out_uv_f32c2) {
  if (!out_uv_f32c2) return false;
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  uint32_t w=0,h=0;
  f.read(reinterpret_cast<char*>(&w), sizeof(uint32_t));
  f.read(reinterpret_cast<char*>(&h), sizeof(uint32_t));
  if (w==0 || h==0 || w>16384 || h>16384) return false;

  cv::Mat m((int)h, (int)w, CV_32FC2);
  for (uint32_t y=0;y<h;++y) {
    cv::Vec2f* p = m.ptr<cv::Vec2f>((int)y);
    f.read(reinterpret_cast<char*>(p), (std::streamsize)(w * sizeof(cv::Vec2f)));
    if (!f) return false;
  }
  *out_uv_f32c2 = m;
  return true;
}
#endif

} // namespace cir::calib
