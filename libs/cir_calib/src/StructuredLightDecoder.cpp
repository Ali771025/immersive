#include <cir/calib/StructuredLightDecoder.hpp>
#include <cir/calib/GrayCode.hpp>
#include <algorithm>
#include <stdexcept>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
  #include <opencv2/photo.hpp>
  #include <opencv2/calib3d.hpp>
  #include <opencv2/ximgproc/edge_filter.hpp>
#endif

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV

static cv::Mat toGrayU8(const cv::Mat& src) {
  if (src.empty()) return {};
  if (src.type() == CV_8UC1) return src;
  if (src.type() == CV_8UC3) {
    cv::Mat g; cv::cvtColor(src, g, cv::COLOR_BGR2GRAY); return g;
  }
  if (src.type() == CV_8UC4) {
    cv::Mat g; cv::cvtColor(src, g, cv::COLOR_RGBA2GRAY); return g;
  }
  // fallback
  cv::Mat g;
  src.convertTo(g, CV_8UC1);
  return g;
}

DecodedMap DecodeGrayCode(
  const std::vector<cv::Mat>& x_on,
  const std::vector<cv::Mat>& x_off,
  const std::vector<cv::Mat>& y_on,
  const std::vector<cv::Mat>& y_off,
  const cv::Mat& black,
  const cv::Mat& white,
  int projW,
  int projH,
  const DecodeOptions& opt
) {
  if (projW <= 0 || projH <= 0) throw std::runtime_error("proj size invalid");
  if (black.empty() || white.empty()) throw std::runtime_error("black/white missing");
  const int H = black.rows;
  const int W = black.cols;
  if (white.rows != H || white.cols != W) throw std::runtime_error("black/white size mismatch");

  const int bx = (int)x_on.size();
  const int by = (int)y_on.size();
  if (bx == 0 || by == 0) throw std::runtime_error("no graycode frames");
  if ((int)x_off.size() != bx || (int)y_off.size() != by) throw std::runtime_error("on/off count mismatch");

  // Ensure all frames are gray u8 same size.
  std::vector<cv::Mat> Xon(bx), Xoff(bx), Yon(by), Yoff(by);
  for (int i=0;i<bx;++i) { Xon[i]=toGrayU8(x_on[i]); Xoff[i]=toGrayU8(x_off[i]); }
  for (int i=0;i<by;++i) { Yon[i]=toGrayU8(y_on[i]); Yoff[i]=toGrayU8(y_off[i]); }
  cv::Mat B = toGrayU8(black);
  cv::Mat Wht = toGrayU8(white);

  for (int i=0;i<bx;++i) if (Xon[i].rows!=H||Xon[i].cols!=W||Xoff[i].rows!=H||Xoff[i].cols!=W) throw std::runtime_error("X frame size mismatch");
  for (int i=0;i<by;++i) if (Yon[i].rows!=H||Yon[i].cols!=W||Yoff[i].rows!=H||Yoff[i].cols!=W) throw std::runtime_error("Y frame size mismatch");

  DecodedMap out;
  out.proj_x = cv::Mat(H, W, CV_16U, cv::Scalar(0));
  out.proj_y = cv::Mat(H, W, CV_16U, cv::Scalar(0));
  out.valid  = cv::Mat(H, W, CV_8U,  cv::Scalar(0));

  for (int y=0;y<H;++y) {
    const uint8_t* pb = B.ptr<uint8_t>(y);
    const uint8_t* pw = Wht.ptr<uint8_t>(y);
    uint16_t* px = out.proj_x.ptr<uint16_t>(y);
    uint16_t* py = out.proj_y.ptr<uint16_t>(y);
    uint8_t*  pv = out.valid.ptr<uint8_t>(y);

    for (int x=0;x<W;++x) {
      const float blackv = pb[x] / 255.0f;
      const float whitev = pw[x] / 255.0f;
      const float contrast = whitev - blackv;

      if (contrast < opt.min_contrast) {
        pv[x] = 0;
        continue;
      }

      // Decode X gray code
      uint32_t gx = 0;
      bool ok = true;

      for (int b=0;b<bx;++b) {
        const float on  = Xon[b].ptr<uint8_t>(y)[x] / 255.0f;
        const float off = Xoff[b].ptr<uint8_t>(y)[x] / 255.0f;
        const float diff = on - off; // positive => bit=1
        if (std::abs(diff) < opt.bit_confidence * contrast) { ok=false; break; }
        const int bit = diff > 0 ? 1 : 0;
        gx |= (uint32_t(bit) << b);
      }
      if (!ok) { pv[x]=0; continue; }

      uint32_t bxv = GrayToBinary(gx);

      uint32_t gy = 0;
      for (int b=0;b<by;++b) {
        const float on  = Yon[b].ptr<uint8_t>(y)[x] / 255.0f;
        const float off = Yoff[b].ptr<uint8_t>(y)[x] / 255.0f;
        const float diff = on - off;
        if (std::abs(diff) < opt.bit_confidence * contrast) { ok=false; break; }
        const int bit = diff > 0 ? 1 : 0;
        gy |= (uint32_t(bit) << b);
      }
      if (!ok) { pv[x]=0; continue; }

      uint32_t byv = GrayToBinary(gy);

      if (opt.clamp_to_bounds) {
        if ((int)bxv < 0) bxv = 0;
        if ((int)byv < 0) byv = 0;
        if ((int)bxv >= projW) bxv = (uint32_t)(projW-1);
        if ((int)byv >= projH) byv = (uint32_t)(projH-1);
      }

      px[x] = (uint16_t)bxv;
      py[x] = (uint16_t)byv;
      pv[x] = 255;
    }
  }

  if (opt.median_filter) {
    cv::medianBlur(out.valid, out.valid, opt.median_ksize);
  }

  return out;
}

cv::Mat BuildProjToCanvasUV(
  int projW,
  int projH,
  const DecodedMap& cam2proj,
  int canvasW,
  int canvasH,
  const cv::Mat& guideGray,
  const UvBuildOptions& opt
) {
  if (projW<=0||projH<=0) throw std::runtime_error("proj size invalid");
  if (canvasW<=0||canvasH<=0) throw std::runtime_error("canvas size invalid");
  if (cam2proj.proj_x.empty() || cam2proj.proj_y.empty() || cam2proj.valid.empty()) throw std::runtime_error("decoded map empty");

  cv::Mat valid = cam2proj.valid.clone();
  cv::Mat projX = cam2proj.proj_x.clone();
  cv::Mat projY = cam2proj.proj_y.clone();

  auto runRansacFilter = [&](float reprojThresh) {
    if (!opt.run_ransac || reprojThresh <= 0.0f) return;

    std::vector<cv::Point2f> camPts;
    std::vector<cv::Point2f> projPts;
    std::vector<cv::Point> coords;
    camPts.reserve(valid.rows * valid.cols / 4);
    projPts.reserve(valid.rows * valid.cols / 4);
    coords.reserve(valid.rows * valid.cols / 4);

    for (int y=0; y<valid.rows; ++y) {
      const uint8_t* pv = valid.ptr<uint8_t>(y);
      const uint16_t* px = projX.ptr<uint16_t>(y);
      const uint16_t* py = projY.ptr<uint16_t>(y);
      for (int x=0; x<valid.cols; ++x) {
        if (pv[x] == 0) continue;
        camPts.emplace_back((float)x, (float)y);
        projPts.emplace_back((float)px[x], (float)py[x]);
        coords.emplace_back(x, y);
      }
    }

    if (camPts.size() < 4) return;

    cv::Mat inlierMask;
    cv::Mat H = cv::findHomography(camPts, projPts, cv::RANSAC, reprojThresh, inlierMask);
    if (H.empty() || inlierMask.empty()) return;

    for (int i=0; i<(int)coords.size(); ++i) {
      if (inlierMask.at<uchar>(i) == 0) {
        const cv::Point& p = coords[i];
        valid.at<uint8_t>(p.y, p.x) = 0;
      }
    }
  };

  // Multi-stage RANSAC (coarse then tighter)
  runRansacFilter(opt.ransac_reproj_thresh);
  runRansacFilter(opt.ransac_refine_thresh);

  if (opt.spatial_consistency_px > 0.0f) {
    const int k = (opt.spatial_median_ksize % 2 == 0) ? opt.spatial_median_ksize + 1 : opt.spatial_median_ksize;
    cv::Mat pxF, pyF, mx, my;
    projX.convertTo(pxF, CV_32F);
    projY.convertTo(pyF, CV_32F);
    cv::medianBlur(pxF, mx, std::max(3, k));
    cv::medianBlur(pyF, my, std::max(3, k));
    cv::Mat badX = cv::abs(pxF - mx) > opt.spatial_consistency_px;
    cv::Mat badY = cv::abs(pyF - my) > opt.spatial_consistency_px;
    cv::Mat bad = (badX | badY);
    cv::Mat bad8;
    bad.convertTo(bad8, CV_8U, 255.0);
    cv::bitwise_and(bad8, valid, bad8);
    valid.setTo(0, bad8);
  }

  // accumulate camera coords into projector pixel bins
  cv::Mat acc(projH, projW, CV_32FC2, cv::Scalar(0,0));
  cv::Mat cnt(projH, projW, CV_32FC1, cv::Scalar(0));

  const int H = valid.rows;
  const int W = valid.cols;

  for (int y=0;y<H;++y) {
    const uint8_t* pv = valid.ptr<uint8_t>(y);
    const uint16_t* px = projX.ptr<uint16_t>(y);
    const uint16_t* py = projY.ptr<uint16_t>(y);
    for (int x=0;x<W;++x) {
      if (pv[x] == 0) continue;
      const int u = (int)px[x];
      const int v = (int)py[x];
      if (u<0||u>=projW||v<0||v>=projH) continue;

      const float cu = (float)x / (float)(canvasW - 1);
      const float cv = (float)y / (float)(canvasH - 1);

      cv::Vec2f& a = acc.at<cv::Vec2f>(v,u);
      a[0] += cu;
      a[1] += cv;
      cnt.at<float>(v,u) += 1.0f;
    }
  }

  cv::Mat uv(projH, projW, CV_32FC2, cv::Scalar(0,0));
  cv::Mat filledMask(projH, projW, CV_8U, cv::Scalar(0));

  for (int y=0;y<projH;++y) {
    for (int x=0;x<projW;++x) {
      float c = cnt.at<float>(y,x);
      if (c > 0.0f) {
        cv::Vec2f a = acc.at<cv::Vec2f>(y,x);
        uv.at<cv::Vec2f>(y,x) = cv::Vec2f(a[0]/c, a[1]/c);
        filledMask.at<uint8_t>(y,x) = 255;
      }
    }
  }

  // Fill holes using inpaint, then optionally refine with edge-aware filters.
  cv::Mat badMask;
  cv::bitwise_not(filledMask, badMask);

  std::vector<cv::Mat> ch(2);
  cv::split(uv, ch);
  const double inpaintRadius = std::max(1, opt.inpaint_radius);
  for (int k=0;k<2;++k) {
    cv::inpaint(ch[k], badMask, ch[k], inpaintRadius, cv::INPAINT_TELEA);
  }

  cv::Mat guideF;
  if (!guideGray.empty()) {
    cv::Mat guide;
    if (guideGray.size() == uv.size()) guide = guideGray;
    else cv::resize(guideGray, guide, uv.size(), 0, 0, cv::INTER_AREA);
    double scale = 1.0 / 255.0;
    if (guide.depth() == CV_16U) scale = 1.0 / 65535.0;
    guide.convertTo(guideF, CV_32F, scale);
  }

  if (!guideF.empty()) {
    if (opt.fill_mode == HoleFillMode::GuidedFilter) {
      for (int k=0;k<2;++k) {
        cv::ximgproc::guidedFilter(guideF, ch[k], ch[k],
                                   std::max(2, opt.guided_radius),
                                   std::max(1e-6f, opt.guided_eps));
      }
    } else if (opt.fill_mode == HoleFillMode::JointBilateral) {
      for (int k=0;k<2;++k) {
        cv::ximgproc::jointBilateralFilter(guideF, ch[k], ch[k],
                                           opt.joint_diameter,
                                           opt.joint_sigma_color,
                                           opt.joint_sigma_space);
      }
    }
  }

  cv::merge(ch, uv);

  return uv;
}

cv::Mat DownsampleMask(const cv::Mat& m, int w, int h) {
  cv::Mat out;
  cv::resize(m, out, cv::Size(w,h), 0, 0, cv::INTER_AREA);
  return out;
}

#endif // CIR_CALIB_HAS_OPENCV

} // namespace cir::calib
