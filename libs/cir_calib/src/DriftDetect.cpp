#include <cir/calib/DriftDetect.hpp>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
#endif

#include <fstream>
#include <vector>
#include <cstdint>
#include <stdexcept>

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV
cv::Mat ComputeDriftBaselineBinary(const cv::Mat& gray_u8, const DriftDetectOptions& opt) {
  if (gray_u8.empty() || gray_u8.type() != CV_8U) throw std::runtime_error("ComputeDriftBaselineBinary: gray_u8 invalid");
  const int S = std::max(8, opt.baseline_size);

  cv::Mat bin;
  if (opt.use_otsu) {
    cv::threshold(gray_u8, bin, 0.0, 255.0, cv::THRESH_BINARY | cv::THRESH_OTSU);
  } else {
    cv::threshold(gray_u8, bin, (double)opt.manual_threshold, 255.0, cv::THRESH_BINARY);
  }

  // Downsample (area) then re-threshold to get clean binary.
  cv::Mat small;
  cv::resize(bin, small, cv::Size(S, S), 0, 0, cv::INTER_AREA);
  cv::threshold(small, small, 127.0, 255.0, cv::THRESH_BINARY);
  return small;
}

double DriftErrorPercent(const cv::Mat& baseline_a, const cv::Mat& baseline_b) {
  if (baseline_a.empty() || baseline_b.empty()) return 100.0;
  if (baseline_a.size() != baseline_b.size() || baseline_a.type() != CV_8U || baseline_b.type() != CV_8U) return 100.0;
  cv::Mat diff;
  cv::absdiff(baseline_a, baseline_b, diff);
  const double meanv = cv::mean(diff)[0];
  return (meanv / 255.0) * 100.0;
}

bool SaveBaselineFile(const std::string& path, const cv::Mat& baseline_u8) {
  if (baseline_u8.empty() || baseline_u8.type()!=CV_8U) return false;
  const uint32_t w = (uint32_t)baseline_u8.cols;
  const uint32_t h = (uint32_t)baseline_u8.rows;

  std::ofstream f(path, std::ios::binary);
  if (!f) return false;
  f.write(reinterpret_cast<const char*>(&w), sizeof(uint32_t));
  f.write(reinterpret_cast<const char*>(&h), sizeof(uint32_t));
  for (uint32_t y=0;y<h;++y) {
    const uint8_t* p = baseline_u8.ptr<uint8_t>((int)y);
    f.write(reinterpret_cast<const char*>(p), (std::streamsize)w);
  }
  return true;
}

bool LoadBaselineFile(const std::string& path, cv::Mat* out_baseline_u8) {
  if (!out_baseline_u8) return false;
  std::ifstream f(path, std::ios::binary);
  if (!f) return false;
  uint32_t w=0,h=0;
  f.read(reinterpret_cast<char*>(&w), sizeof(uint32_t));
  f.read(reinterpret_cast<char*>(&h), sizeof(uint32_t));
  if (w==0 || h==0 || w>4096 || h>4096) return false;

  std::vector<uint8_t> buf((size_t)w * (size_t)h);
  f.read(reinterpret_cast<char*>(buf.data()), (std::streamsize)buf.size());
  if (!f) return false;

  cv::Mat m((int)h, (int)w, CV_8U);
  std::memcpy(m.data, buf.data(), buf.size());
  *out_baseline_u8 = m;
  return true;
}
#endif

} // namespace cir::calib
