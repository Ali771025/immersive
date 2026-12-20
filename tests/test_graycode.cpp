#include <cir/calib/GrayCode.hpp>
#include <cir/calib/StructuredLightDecoder.hpp>
#include <iostream>
#include <vector>
#include <cmath>

#if !CIR_CALIB_HAS_OPENCV
int main() {
  std::cout << "OpenCV not found; cir_calib tests skipped.\n";
  return 0;
}
#else
#include <opencv2/imgproc.hpp>

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

static void test_graycode_pattern_bit0() {
  const int W=8, H=1;
  auto p = cir::calib::MakeGrayCodePatternX(W,H,0,false);
  require(p.type()==CV_8UC1, "pattern type");
  const uint8_t expected[8] = {0,255,255,0,0,255,255,0};
  for (int x=0;x<W;++x) {
    require(p.at<uint8_t>(0,x)==expected[x], "pattern bit0 mismatch");
  }
}

static void test_decode_identity_small() {
  const int projW=8, projH=4;
  const int camW=projW, camH=projH;

  const int bx = cir::calib::GrayBitsFor(projW);
  const int by = cir::calib::GrayBitsFor(projH);

  cv::Mat black = cir::calib::MakeSolid(camW, camH, 0);
  cv::Mat white = cir::calib::MakeSolid(camW, camH, 255);

  std::vector<cv::Mat> x_on, x_off, y_on, y_off;
  x_on.reserve(bx); x_off.reserve(bx);
  y_on.reserve(by); y_off.reserve(by);

  for (int b=0;b<bx;++b) {
    auto on  = cir::calib::MakeGrayCodePatternX(projW, projH, b, false);
    auto off = cir::calib::MakeGrayCodePatternX(projW, projH, b, true);
    x_on.push_back(on);
    x_off.push_back(off);
  }
  for (int b=0;b<by;++b) {
    auto on  = cir::calib::MakeGrayCodePatternY(projW, projH, b, false);
    auto off = cir::calib::MakeGrayCodePatternY(projW, projH, b, true);
    y_on.push_back(on);
    y_off.push_back(off);
  }

  cir::calib::DecodeOptions opt;
  opt.min_contrast = 0.01f;
  opt.bit_confidence = 0.01f;
  opt.median_filter = false;

  auto decoded = cir::calib::DecodeGrayCode(x_on, x_off, y_on, y_off, black, white, projW, projH, opt);

  require(decoded.valid.rows==camH && decoded.valid.cols==camW, "decoded size");

  for (int y=0;y<camH;++y) {
    for (int x=0;x<camW;++x) {
      require(decoded.valid.at<uint8_t>(y,x)==255, "valid should be 255");
      require((int)decoded.proj_x.at<uint16_t>(y,x)==x, "proj_x identity");
      require((int)decoded.proj_y.at<uint16_t>(y,x)==y, "proj_y identity");
    }
  }
}

int main() {
  test_graycode_pattern_bit0();
  test_decode_identity_small();
  std::cout << "cir_tests.graycode OK\n";
  return 0;
}
#endif
