#include <cir/video/DmabufFrame.hpp>

#include <unistd.h>
#include <gst/gst.h>

namespace cir::video {

DmabufFrame::~DmabufFrame() {
  // Release GStreamer sample hold first (returns buffer to pool).
  if (gst_sample) {
    gst_sample_unref(reinterpret_cast<GstSample*>(gst_sample));
    gst_sample = nullptr;
  }

  // Close duplicated fds.
  if (plane0.fd >= 0) ::close(plane0.fd);
  if (plane1.fd >= 0) ::close(plane1.fd);
  plane0.fd = -1;
  plane1.fd = -1;
}

} // namespace cir::video
