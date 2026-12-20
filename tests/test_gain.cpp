#include <cir/calib/Photometric.hpp>
#include <iostream>

#if !CIR_CALIB_HAS_OPENCV
int main() { return 0; }
#else
#include <opencv2/imgproc.hpp>

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

int main() {
  const int W=16, H=8;
  cv::Mat ref(H,W,CV_32F, cv::Scalar(0.8f));
  cv::Mat cur(H,W,CV_32F, cv::Scalar(0.4f));
  cv::Mat mask(H,W,CV_8U, cv::Scalar(255));

  cir::calib::GainOptions opt;
  opt.gain_min = 0.5f;
  opt.gain_max = 2.0f;

  auto gain_u16 = cir::calib::ComputeGainMapUNorm16(ref, cur, mask, opt);
  require(gain_u16.type()==CV_16U, "gain_u16 type");

  // Expected gain = 2.0 clamped at gain_max=2.0 => should map to 65535.
  for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
    require(gain_u16.at<uint16_t>(y,x) > 65000, "gain should be near max");
  }

  std::cout << "cir_tests.gain OK\n";
  return 0;
}
#endif
