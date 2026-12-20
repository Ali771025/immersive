#include <cir/calib/BlendAuto.hpp>
#include <stdexcept>
#include <algorithm>
#include <cmath>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
#endif

namespace cir::calib {

#if CIR_CALIB_HAS_OPENCV
std::vector<cv::Mat> GenerateBlendWeights(const std::vector<cv::Mat>& coverageMasks, const BlendOptions& opt) {
  if (coverageMasks.empty()) throw std::runtime_error("no coverage masks");
  const int H = coverageMasks[0].rows;
  const int W = coverageMasks[0].cols;
  for (const auto& m : coverageMasks) {
    if (m.empty() || m.rows!=H || m.cols!=W || m.type()!=CV_8U) throw std::runtime_error("coverage masks mismatch");
  }

  const int N = (int)coverageMasks.size();
  std::vector<float> priority(N, 1.0f);
  if (!opt.priorities.empty()) {
    if ((int)opt.priorities.size() != N) throw std::runtime_error("blend priorities size mismatch");
    for (int i=0;i<N;++i) priority[i] = std::max(0.0f, opt.priorities[i]);
  }

  std::vector<cv::Mat> dist(N);

  for (int i=0;i<N;++i) {
    // distanceTransform expects background=0. So use mask as foreground (255) => invert to get background.
    cv::Mat inv;
    cv::threshold(coverageMasks[i], inv, 1, 255, cv::THRESH_BINARY_INV);
    cv::distanceTransform(inv, dist[i], cv::DIST_L2, 3);
    // Convert distance from background to "inside distance": we want larger in center, 0 at edge.
    // A simple trick: compute distance inside by distanceTransform on mask itself.
    cv::Mat inside;
    cv::Mat maskBin;
    cv::threshold(coverageMasks[i], maskBin, 1, 255, cv::THRESH_BINARY);
    cv::distanceTransform(maskBin, inside, cv::DIST_L2, 3);
    dist[i] = inside;

    if (opt.power != 1.0f) {
      cv::pow(dist[i], opt.power, dist[i]);
    }
    if (opt.blur_sigma > 0.0f) {
      cv::GaussianBlur(dist[i], dist[i], cv::Size(0,0), opt.blur_sigma);
    }
  }

  std::vector<std::vector<uint8_t>> adj(N, std::vector<uint8_t>(N, 0));
  for (int i=0;i<N;++i) adj[i][i] = 1;
  for (int i=0;i<N;++i) {
    for (int j=i+1;j<N;++j) {
      cv::Mat inter;
      cv::bitwise_and(coverageMasks[i], coverageMasks[j], inter);
      if (cv::countNonZero(inter) > 0) {
        adj[i][j] = 1;
        adj[j][i] = 1;
      }
    }
  }

  std::vector<cv::Mat> out(N);
  for (int i=0;i<N;++i) {
    out[i] = cv::Mat(H, W, CV_16U, cv::Scalar(0));
  }

  std::vector<int> active;
  active.reserve(N);
  std::vector<float> base(N, 0.0f);
  std::vector<float> score(N, 0.0f);
  const float eps = 1e-6f;

  for (int y=0;y<H;++y) {
    std::vector<const uint8_t*> pm(N);
    std::vector<const float*> pd(N);
    std::vector<uint16_t*> po(N);
    for (int i=0;i<N;++i) {
      pm[i] = coverageMasks[i].ptr<uint8_t>(y);
      pd[i] = dist[i].ptr<float>(y);
      po[i] = out[i].ptr<uint16_t>(y);
    }

    for (int x=0;x<W;++x) {
      active.clear();
      for (int i=0;i<N;++i) {
        if (pm[i][x] > 0) active.push_back(i);
      }

      if (active.empty()) {
        continue;
      }
      if (active.size() == 1) {
        po[active[0]][x] = 65535;
        continue;
      }

      for (int idx : active) {
        base[idx] = pd[idx][x] * priority[idx];
        score[idx] = 1.0f;
      }

      for (size_t a=0; a<active.size(); ++a) {
        const int i = active[a];
        for (size_t b=a+1; b<active.size(); ++b) {
          const int j = active[b];
          if (!adj[i][j]) continue;
          const float bi = base[i];
          const float bj = base[j];
          const float denom = bi + bj;
          float wi = 0.0f;
          float wj = 0.0f;
          if (denom > eps) {
            wi = bi / denom;
            wj = bj / denom;
          } else {
            const float pi = priority[i];
            const float pj = priority[j];
            const float pden = pi + pj;
            if (pden > eps) {
              wi = pi / pden;
              wj = pj / pden;
            } else {
              wi = 0.5f;
              wj = 0.5f;
            }
          }
          score[i] *= wi;
          score[j] *= wj;
        }
      }

      float sumScore = 0.0f;
      for (int idx : active) sumScore += score[idx];

      if (sumScore <= eps) {
        float sumPriority = 0.0f;
        for (int idx : active) sumPriority += priority[idx];
        if (sumPriority <= eps) {
          const float eq = 1.0f / (float)active.size();
          for (int idx : active) {
            po[idx][x] = (uint16_t)std::lround(eq * 65535.0f);
          }
        } else {
          const float inv = 1.0f / sumPriority;
          for (int idx : active) {
            const float w = priority[idx] * inv;
            po[idx][x] = (uint16_t)std::lround(w * 65535.0f);
          }
        }
      } else {
        const float inv = 1.0f / sumScore;
        for (int idx : active) {
          float w = score[idx] * inv;
          w = std::max(0.0f, std::min(1.0f, w));
          po[idx][x] = (uint16_t)std::lround(w * 65535.0f);
        }
      }
    }
  }

  return out;
}
#endif

} // namespace cir::calib
