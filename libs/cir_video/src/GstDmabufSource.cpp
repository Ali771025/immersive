#include <cir/video/GstDmabufSource.hpp>

#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>

#include <unistd.h>
#include <mutex>
#include <cstring>
#include <cstdlib>
#include <atomic>
#include <deque>
#include <thread>

#if __has_include(<gst/allocators/gstdmabuf.h>)
  #include <gst/allocators/gstdmabuf.h>
  #define CIR_HAS_GST_DMABUF 1
#else
  #define CIR_HAS_GST_DMABUF 0
#endif

static bool parseDrmModifierFromCaps(GstCaps* caps, uint64_t* out_mod) {
  if (!caps || !out_mod) return false;
  if (gst_caps_get_size(caps) < 1) return false;
  GstStructure* st = gst_caps_get_structure(caps, 0);
  if (!st) return false;

  auto parse_str = [&](const char* s) -> bool {
    if (!s) return false;
    // Common forms:
    //  - "NV12"
    //  - "NV12:0x0000000000000000"
    //  - "NV12:0x0400000000000001"
    const char* colon = strchr(s, ':');
    if (!colon) return false;
    const char* modStr = colon + 1;
    if (!modStr || !*modStr) return false;
    char* endp = nullptr;
    uint64_t v = strtoull(modStr, &endp, 0); // accepts 0x...
    if (endp == modStr) return false;
    *out_mod = v;
    return true;
  };

  // 1) drm-format string
  if (gst_structure_has_field(st, "drm-format")) {
    const char* s = gst_structure_get_string(st, "drm-format");
    if (parse_str(s)) return true;
  }
  if (gst_structure_has_field(st, "drm_format")) {
    const char* s = gst_structure_get_string(st, "drm_format");
    if (parse_str(s)) return true;
  }

  // 2) explicit uint64 fields
  guint64 v = 0;
  if (gst_structure_get_uint64(st, "modifier", &v)) { *out_mod = (uint64_t)v; return true; }
  if (gst_structure_get_uint64(st, "drm-modifier", &v)) { *out_mod = (uint64_t)v; return true; }
  if (gst_structure_get_uint64(st, "drm_modifier", &v)) { *out_mod = (uint64_t)v; return true; }

  return false;
}

namespace cir::video {

struct GstDmabufSource::Impl {
  GstElement* pipeline = nullptr;
  GstElement* sink = nullptr;
  GstBus* bus = nullptr;
  std::thread busThread;
  std::atomic<bool> busRunning{false};

  mutable std::mutex mtx;
  std::shared_ptr<DmabufFrame> latest;

  std::mutex msgMutex;
  std::deque<std::string> errors;
  std::deque<std::string> warnings;
  std::atomic<uint64_t> framesReceived{0};

  bool running = false;

  static GstFlowReturn OnNewSample(GstAppSink* appsink, gpointer user_data);
};

GstFlowReturn GstDmabufSource::Impl::OnNewSample(GstAppSink* appsink, gpointer user_data) {
  auto* impl = reinterpret_cast<Impl*>(user_data);
  if (!impl) return GST_FLOW_ERROR;

  GstSample* sample = gst_app_sink_pull_sample(appsink);
  if (!sample) return GST_FLOW_OK;

  GstBuffer* buf = gst_sample_get_buffer(sample);
  GstCaps* caps = gst_sample_get_caps(sample);

  if (!buf || !caps) {
    gst_sample_unref(sample);
    return GST_FLOW_OK;
  }

  GstVideoInfo vinfo;
  if (!gst_video_info_from_caps(&vinfo, caps)) {
    gst_sample_unref(sample);
    return GST_FLOW_OK;
  }

  // Require NV12
  if (GST_VIDEO_INFO_FORMAT(&vinfo) != GST_VIDEO_FORMAT_NV12) {
    gst_sample_unref(sample);
    return GST_FLOW_OK;
  }

  GstVideoMeta* vmeta = gst_buffer_get_video_meta(buf);
  if (!vmeta) {
    gst_sample_unref(sample);
    return GST_FLOW_OK;
  }

#if !CIR_HAS_GST_DMABUF
  // DMABUF allocator headers not available at build time.
  gst_sample_unref(sample);
  return GST_FLOW_OK;
#else
  const guint nmem = gst_buffer_n_memory(buf);
  if (nmem == 0) {
    gst_sample_unref(sample);
    return GST_FLOW_OK;
  }

  auto frame = std::make_shared<DmabufFrame>();
  frame->width = (int)GST_VIDEO_INFO_WIDTH(&vinfo);
  frame->height = (int)GST_VIDEO_INFO_HEIGHT(&vinfo);
  frame->pts_ns = GST_BUFFER_PTS_IS_VALID(buf) ? (uint64_t)GST_BUFFER_PTS(buf) : 0;

  // Plane metadata from GstVideoMeta
  frame->plane0.offset = vmeta->offset[0];
  frame->plane1.offset = vmeta->offset[1];
  frame->plane0.stride = vmeta->stride[0];
  frame->plane1.stride = vmeta->stride[1];

  // Memory blocks:
  // - sometimes each plane is a separate GstMemory
  // - sometimes both planes share a single dmabuf, with different offsets
  auto get_fd_dup = [&](guint memIndex) -> int {
    GstMemory* mem = gst_buffer_peek_memory(buf, memIndex);
    if (!mem) return -1;
    if (!gst_is_dmabuf_memory(mem)) return -1;
    const int fd = gst_dmabuf_memory_get_fd(mem);
    if (fd < 0) return -1;
    // duplicate FD so it stays valid after sample is unreffed
    return ::dup(fd);
  };

  if (nmem >= 2) {
    frame->plane0.fd = get_fd_dup(0);
    frame->plane1.fd = get_fd_dup(1);
  } else {
    // single dmabuf for both planes
    const int fd = get_fd_dup(0);
    frame->plane0.fd = fd;
    frame->plane1.fd = (fd >= 0) ? ::dup(fd) : -1;
  }

  if (frame->plane0.fd < 0 || frame->plane1.fd < 0) {
    // Not a dmabuf frame
    gst_sample_unref(sample);
    return GST_FLOW_OK;
  }

  // Try to extract drm format modifier from caps (important for non-linear dmabufs).
  uint64_t mod = 0;
  if (parseDrmModifierFromCaps(caps, &mod)) {
    frame->has_drm_modifier = true;
    frame->drm_modifier = mod;
  }

  // Hold a ref to the sample so the dmabuf is not returned to a buffer pool
  // while the GPU is sampling it. (Release happens in DmabufFrame destructor.)
  frame->gst_sample = gst_sample_ref(sample);

  {
    std::lock_guard<std::mutex> lk(impl->mtx);
    impl->latest = frame;
  }
  impl->framesReceived.fetch_add(1);

  gst_sample_unref(sample);
  return GST_FLOW_OK;
#endif
}

GstDmabufSource::GstDmabufSource() : m_impl(std::make_unique<Impl>()) {
  static std::once_flag once;
  std::call_once(once, [](){ gst_init(nullptr, nullptr); });
}

GstDmabufSource::~GstDmabufSource() {
  Stop();
}

bool GstDmabufSource::Start(const std::string& pipeline, std::string* err_out) {
  Stop();

  GError* err = nullptr;
  GstElement* p = gst_parse_launch(pipeline.c_str(), &err);
  if (err || !p) {
    if (err_out) *err_out = err ? err->message : "gst_parse_launch failed";
    if (err) g_error_free(err);
    if (p) gst_object_unref(p);
    return false;
  }

  GstElement* sink = GST_IS_PIPELINE(p) ? gst_bin_get_by_name(GST_BIN(p), "appsink") : nullptr;
  if (!sink || !GST_IS_APP_SINK(sink)) {
    if (err_out) *err_out = "Pipeline must contain appsink name=appsink";
    if (sink) gst_object_unref(sink);
    gst_object_unref(p);
    return false;
  }

  gst_app_sink_set_emit_signals((GstAppSink*)sink, TRUE);
  gst_app_sink_set_drop((GstAppSink*)sink, TRUE);
  gst_app_sink_set_max_buffers((GstAppSink*)sink, 2);

  GstAppSinkCallbacks cbs{};
  cbs.new_sample = &Impl::OnNewSample;
  gst_app_sink_set_callbacks(GST_APP_SINK(sink), &cbs, m_impl.get(), nullptr);

  m_impl->pipeline = p;
  m_impl->sink = sink;
  m_impl->running = true;
  m_impl->framesReceived.store(0);
  {
    std::lock_guard<std::mutex> lk(m_impl->msgMutex);
    m_impl->errors.clear();
    m_impl->warnings.clear();
  }

  if (gst_element_set_state(p, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    if (err_out) *err_out = "Failed to set pipeline to PLAYING.";
    Stop();
    return false;
  }

  m_impl->bus = gst_element_get_bus(p);
  m_impl->busRunning.store(true);
  m_impl->busThread = std::thread([this]() {
    while (m_impl && m_impl->busRunning.load()) {
      GstMessage* msg = gst_bus_timed_pop_filtered(
        m_impl->bus,
        100 * GST_MSECOND,
        (GstMessageType)(GST_MESSAGE_ERROR | GST_MESSAGE_WARNING | GST_MESSAGE_EOS));
      if (!msg) continue;
      if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
        GError* err = nullptr;
        gchar* dbg = nullptr;
        gst_message_parse_error(msg, &err, &dbg);
        std::string text = err && err->message ? err->message : "GStreamer error";
        if (dbg && *dbg) {
          text += " (";
          text += dbg;
          text += ")";
        }
        if (err) g_error_free(err);
        if (dbg) g_free(dbg);
        std::lock_guard<std::mutex> lk(m_impl->msgMutex);
        m_impl->errors.push_back(text);
      } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_WARNING) {
        GError* err = nullptr;
        gchar* dbg = nullptr;
        gst_message_parse_warning(msg, &err, &dbg);
        std::string text = err && err->message ? err->message : "GStreamer warning";
        if (dbg && *dbg) {
          text += " (";
          text += dbg;
          text += ")";
        }
        if (err) g_error_free(err);
        if (dbg) g_free(dbg);
        std::lock_guard<std::mutex> lk(m_impl->msgMutex);
        m_impl->warnings.push_back(text);
      } else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
        std::lock_guard<std::mutex> lk(m_impl->msgMutex);
        m_impl->warnings.push_back("GStreamer EOS");
      }
      gst_message_unref(msg);
    }
  });

  return true;
}

void GstDmabufSource::Stop() {
  if (!m_impl->running) return;

  if (m_impl->busRunning.load()) {
    m_impl->busRunning.store(false);
    if (m_impl->busThread.joinable()) m_impl->busThread.join();
  }
  if (m_impl->bus) {
    gst_object_unref(GST_OBJECT(m_impl->bus));
    m_impl->bus = nullptr;
  }

  if (m_impl->pipeline) {
    gst_element_set_state(m_impl->pipeline, GST_STATE_NULL);
    gst_object_unref(m_impl->pipeline);
  }
  if (m_impl->sink) {
    gst_object_unref(m_impl->sink);
  }
  m_impl->pipeline = nullptr;
  m_impl->sink = nullptr;
  m_impl->running = false;

  std::lock_guard<std::mutex> lk(m_impl->mtx);
  m_impl->latest.reset();
}

bool GstDmabufSource::IsRunning() const {
  return m_impl->running;
}

uint64_t GstDmabufSource::FramesReceived() const {
  return m_impl ? m_impl->framesReceived.load() : 0;
}

bool GstDmabufSource::PopLastError(std::string* out) {
  if (!m_impl || !out) return false;
  std::lock_guard<std::mutex> lk(m_impl->msgMutex);
  if (m_impl->errors.empty()) return false;
  *out = m_impl->errors.front();
  m_impl->errors.pop_front();
  return true;
}

bool GstDmabufSource::PopLastWarning(std::string* out) {
  if (!m_impl || !out) return false;
  std::lock_guard<std::mutex> lk(m_impl->msgMutex);
  if (m_impl->warnings.empty()) return false;
  *out = m_impl->warnings.front();
  m_impl->warnings.pop_front();
  return true;
}

std::shared_ptr<DmabufFrame> GstDmabufSource::LatestFrame() const {
  std::lock_guard<std::mutex> lk(m_impl->mtx);
  return m_impl->latest;
}

} // namespace cir::video
