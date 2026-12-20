#include <cir/calib/BlendAuto.hpp>
#include <cir/calib/Photometric.hpp>
#include <cir/calib/StructuredLightDecoder.hpp>
#include <cir/calib/GrayCode.hpp>

#include <iostream>
#include <vector>
#include <cmath>
#include <filesystem>

#if !CIR_CALIB_HAS_OPENCV
int main() {
  std::cout << "OpenCV not found; golden image tests skipped.\n";
  return 0;
}
#else
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

static double mae_u16(const cv::Mat& a, const cv::Mat& b) {
  require(a.size()==b.size() && a.type()==b.type(), "mae_u16: size/type mismatch");
  cv::Mat diff;
  cv::absdiff(a,b,diff);
  return cv::mean(diff)[0];
}

static double mae_u8(const cv::Mat& a, const cv::Mat& b) {
  require(a.size()==b.size() && a.type()==b.type(), "mae_u8: size/type mismatch");
  cv::Mat diff;
  cv::absdiff(a,b,diff);
  return cv::mean(diff)[0];
}

int main() {
  const std::filesystem::path goldenDir = std::filesystem::path(__FILE__).parent_path() / "golden";

  // --- Blend weights golden ---
  const int W=64, H=32;
  cv::Mat cov0(H, W, CV_8U, cv::Scalar(0));
  cv::Mat cov1(H, W, CV_8U, cv::Scalar(0));
  cov0(cv::Rect(0,0,48,H)).setTo(255);
  cov1(cv::Rect(16,0,48,H)).setTo(255);

  std::vector<cv::Mat> weights = cir::calib::GenerateBlendWeights({cov0,cov1});
  require(weights.size()==2, "blend weights size != 2");
  require(weights[0].type()==CV_16U && weights[1].type()==CV_16U, "blend weights must be CV_16U");

  cv::Mat g0 = cv::imread((goldenDir/"blend_w0_u16.png").string(), cv::IMREAD_UNCHANGED);
  cv::Mat g1 = cv::imread((goldenDir/"blend_w1_u16.png").string(), cv::IMREAD_UNCHANGED);
  require(!g0.empty() && !g1.empty(), "failed to load golden blend images");
  require(g0.type()==CV_16U && g1.type()==CV_16U, "golden blend images must be 16-bit");

  const double mae0 = mae_u16(weights[0], g0);
  const double mae1 = mae_u16(weights[1], g1);
  // Allow tiny rounding differences across OpenCV builds.
  require(mae0 <= 2.0, "blend_w0_u16 MAE too high");
  require(mae1 <= 2.0, "blend_w1_u16 MAE too high");

  // --- Gain map golden ---
  // Synthetic vignette: center bright, corners darker.
  cv::Mat refF(H, W, CV_32F, cv::Scalar(1.0f));
  cv::Mat curF(H, W, CV_32F);
  for (int y=0;y<H;++y) {
    for (int x=0;x<W;++x) {
      const float fx = (x - (W-1)*0.5f) / ((W-1)*0.5f);
      const float fy = (y - (H-1)*0.5f) / ((H-1)*0.5f);
      const float r = std::sqrt(fx*fx + fy*fy) / std::sqrt(2.0f);
      const float v = 1.0f - 0.4f * std::min(1.0f, std::max(0.0f, r));
      curF.at<float>(y,x) = v;
    }
  }
  cv::Mat valid(H, W, CV_8U, cv::Scalar(255));
  cir::calib::GainOptions go;
  go.gain_min = 0.6f;
  go.gain_max = 1.4f;
  cv::Mat gainU16 = cir::calib::ComputeGainMapUNorm16(refF, curF, valid, go);

  cv::Mat gg = cv::imread((goldenDir/"gain_u16.png").string(), cv::IMREAD_UNCHANGED);
  require(!gg.empty(), "failed to load golden gain image");
  require(gg.type()==CV_16U, "golden gain must be 16-bit");
  const double maeG = mae_u16(gainU16, gg);
  require(maeG <= 2.0, "gain_u16 MAE too high");

  // --- Structured light decode golden ---
  const int projW = 8, projH = 4;
  const int camW = projW, camH = projH;

  const int bx = cir::calib::GrayBitsFor(projW);
  const int by = cir::calib::GrayBitsFor(projH);

  cv::Mat black = cir::calib::MakeSolid(camW, camH, 0);
  cv::Mat white = cir::calib::MakeSolid(camW, camH, 255);

  std::vector<cv::Mat> x_on, x_off, y_on, y_off;
  x_on.reserve(bx); x_off.reserve(bx);
  y_on.reserve(by); y_off.reserve(by);

  for (int b=0;b<bx;++b) {
    x_on.push_back(cir::calib::MakeGrayCodePatternX(projW, projH, b, false));
    x_off.push_back(cir::calib::MakeGrayCodePatternX(projW, projH, b, true));
  }
  for (int b=0;b<by;++b) {
    y_on.push_back(cir::calib::MakeGrayCodePatternY(projW, projH, b, false));
    y_off.push_back(cir::calib::MakeGrayCodePatternY(projW, projH, b, true));
  }

  cir::calib::DecodeOptions opt;
  opt.min_contrast = 0.01f;
  opt.bit_confidence = 0.01f;
  opt.median_filter = false;

  auto decoded = cir::calib::DecodeGrayCode(x_on, x_off, y_on, y_off, black, white, projW, projH, opt);

  cv::Mat gx = cv::imread((goldenDir/"decode_proj_x_u16.png").string(), cv::IMREAD_UNCHANGED);
  cv::Mat gy = cv::imread((goldenDir/"decode_proj_y_u16.png").string(), cv::IMREAD_UNCHANGED);
  cv::Mat gv = cv::imread((goldenDir/"decode_valid_u8.png").string(), cv::IMREAD_UNCHANGED);
  require(!gx.empty() && !gy.empty() && !gv.empty(), "failed to load golden decode images");
  require(gx.type()==CV_16U && gy.type()==CV_16U, "golden decode proj must be 16-bit");
  require(gv.type()==CV_8U, "golden decode valid must be 8-bit");

  require(mae_u16(decoded.proj_x, gx) <= 0.0, "decode proj_x mismatch");
  require(mae_u16(decoded.proj_y, gy) <= 0.0, "decode proj_y mismatch");
  require(mae_u8(decoded.valid, gv) <= 0.0, "decode valid mismatch");

  std::cout << "Golden image tests: OK\n";
  return 0;
}
#endif
