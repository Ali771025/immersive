#include <cir/calib/BlendAuto.hpp>
#include <iostream>
#include <vector>
#include <cmath>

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
  // Two overlapping rectangles in a 64x32 canvas
  const int W=64, H=32;
  cv::Mat a(H,W,CV_8U, cv::Scalar(0));
  cv::Mat b(H,W,CV_8U, cv::Scalar(0));
  cv::rectangle(a, cv::Rect(0,0,40,H), cv::Scalar(255), cv::FILLED);
  cv::rectangle(b, cv::Rect(24,0,40,H), cv::Scalar(255), cv::FILLED);

  std::vector<cv::Mat> cov = {a,b};
  cir::calib::BlendOptions opt; opt.power = 1.0f;
  auto w = cir::calib::GenerateBlendWeights(cov, opt);
  require(w.size()==2, "weights count");
  require(w[0].type()==CV_16U && w[1].type()==CV_16U, "weights type");

  // In overlap region, w0+w1 should be close to 65535.
  for (int y=0;y<H;++y) {
    for (int x=24;x<40;++x) {
      const uint16_t w0 = w[0].at<uint16_t>(y,x);
      const uint16_t w1 = w[1].at<uint16_t>(y,x);
      const int sum = (int)w0 + (int)w1;
      require(std::abs(sum - 65535) < 800, "weight sum not approx 65535");
    }
  }

  std::cout << "cir_tests.blend OK\n";
  return 0;
}
#endif
