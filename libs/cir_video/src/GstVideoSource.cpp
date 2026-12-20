#include "cir/video/GstVideoSource.hpp"

#include <gst/gst.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>

#include <cstring>
#include <sstream>
#include <thread>
#include <deque>

namespace cir::video {

struct GstVideoSource::Impl {
  GstElement* pipeline = nullptr;
  GstAppSink* appsink = nullptr;
  GstBus* bus = nullptr;
  std::thread busThread;
  std::atomic<bool> busRunning{false};

  mutable std::mutex mtx;
  VideoFramePtr latest;

  std::mutex msgMutex;
  std::deque<std::string> errors;
  std::deque<std::string> warnings;

  std::atomic<uint64_t> framesDropped{0};
  std::atomic<int64_t> lastLatencyUs{0};
  std::atomic<int64_t> avgLatencyUs{0};
  std::atomic<uint64_t> lastPtsNs{0};
  std::atomic<uint64_t> frameDurationNs{0};

  static GstFlowReturn OnNewSample(GstAppSink* sink, gpointer userData) {
    auto* self = reinterpret_cast<GstVideoSource*>(userData);
    if (!self || !self->m_impl) return GST_FLOW_OK;

    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) return GST_FLOW_OK;

    GstCaps* caps = gst_sample_get_caps(sample);
    GstBuffer* buffer = gst_sample_get_buffer(sample);

    if (!caps || !buffer) {
      gst_sample_unref(sample);
      return GST_FLOW_OK;
    }

    GstVideoInfo info;
    if (!gst_video_info_from_caps(&info, caps)) {
      gst_sample_unref(sample);
      return GST_FLOW_OK;
    }

    const int w = GST_VIDEO_INFO_WIDTH(&info);
    const int h = GST_VIDEO_INFO_HEIGHT(&info);
    const GstVideoFormat fmt = GST_VIDEO_INFO_FORMAT(&info);
    const bool isRgba16 = (fmt == GST_VIDEO_FORMAT_RGBA64_LE || fmt == GST_VIDEO_FORMAT_RGBA64_BE);
    enum class Packed8Mode {
      RGBA,
      RGBx,
      BGRA,
      BGRx,
      xRGB,
      xBGR,
      ARGB,
      ABGR,
      RGB,
      BGR,
      Unsupported
    };
    Packed8Mode packed8 = Packed8Mode::Unsupported;
    if (!isRgba16) {
      switch (fmt) {
        case GST_VIDEO_FORMAT_RGBA: packed8 = Packed8Mode::RGBA; break;
        case GST_VIDEO_FORMAT_RGBx: packed8 = Packed8Mode::RGBx; break;
        case GST_VIDEO_FORMAT_BGRA: packed8 = Packed8Mode::BGRA; break;
        case GST_VIDEO_FORMAT_BGRx: packed8 = Packed8Mode::BGRx; break;
        case GST_VIDEO_FORMAT_xRGB: packed8 = Packed8Mode::xRGB; break;
        case GST_VIDEO_FORMAT_xBGR: packed8 = Packed8Mode::xBGR; break;
        case GST_VIDEO_FORMAT_ARGB: packed8 = Packed8Mode::ARGB; break;
        case GST_VIDEO_FORMAT_ABGR: packed8 = Packed8Mode::ABGR; break;
        case GST_VIDEO_FORMAT_RGB:  packed8 = Packed8Mode::RGB; break;
        case GST_VIDEO_FORMAT_BGR:  packed8 = Packed8Mode::BGR; break;
        default: break;
      }
    }

    const int fps_n = GST_VIDEO_INFO_FPS_N(&info);
    const int fps_d = GST_VIDEO_INFO_FPS_D(&info);
    if (fps_n > 0 && fps_d > 0) {
      const uint64_t frameNs = (uint64_t)GST_SECOND * (uint64_t)fps_d / (uint64_t)fps_n;
      self->m_impl->frameDurationNs.store(frameNs);
    }

    GstVideoFrame vframe;
    if (!gst_video_frame_map(&vframe, &info, buffer, GST_MAP_READ)) {
      gst_sample_unref(sample);
      return GST_FLOW_OK;
    }

    if (!isRgba16 && packed8 == Packed8Mode::Unsupported) {
      std::lock_guard<std::mutex> lk(self->m_impl->msgMutex);
      const char* fmtName = gst_video_format_to_string(fmt);
      self->m_impl->warnings.push_back(
        std::string("Unsupported video format from appsink: ") +
        (fmtName ? fmtName : "unknown"));
      gst_video_frame_unmap(&vframe);
      gst_sample_unref(sample);
      return GST_FLOW_OK;
    }

    auto out = std::make_shared<VideoFrame>();
    out->width = w;
    out->height = h;
    out->format = isRgba16 ? VideoPixelFormat::RGBA16 : VideoPixelFormat::RGBA8;

    const uint8_t* src = (const uint8_t*)GST_VIDEO_FRAME_PLANE_DATA(&vframe, 0);
    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&vframe, 0);

    if (isRgba16) {
      const int rowBytes = w * 4 * (int)sizeof(uint16_t);
      out->bytes_per_row = rowBytes;
      out->rgba16.resize((size_t)w * (size_t)h * 4);
      for (int y = 0; y < h; ++y) {
        std::memcpy(out->rgba16.data() + (size_t)y * (size_t)w * 4,
                    src + (size_t)y * (size_t)stride,
                    (size_t)rowBytes);
      }
    } else {
      const int rowBytes = w * 4;
      out->bytes_per_row = rowBytes;
      out->rgba.resize((size_t)w * (size_t)h * 4);

      for (int y = 0; y < h; ++y) {
        const uint8_t* s = src + (size_t)y * (size_t)stride;
        uint8_t* d = out->rgba.data() + (size_t)y * (size_t)rowBytes;
        switch (packed8) {
          case Packed8Mode::RGBA: {
            std::memcpy(d, s, (size_t)rowBytes);
            break;
          }
          case Packed8Mode::RGBx: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[0];
              d[1] = s[1];
              d[2] = s[2];
              d[3] = 255;
              s += 4;
              d += 4;
            }
            break;
          }
          case Packed8Mode::BGRA:
          case Packed8Mode::BGRx: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[2];
              d[1] = s[1];
              d[2] = s[0];
              d[3] = 255;
              s += 4;
              d += 4;
            }
            break;
          }
          case Packed8Mode::xRGB: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[1];
              d[1] = s[2];
              d[2] = s[3];
              d[3] = 255;
              s += 4;
              d += 4;
            }
            break;
          }
          case Packed8Mode::xBGR: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[3];
              d[1] = s[2];
              d[2] = s[1];
              d[3] = 255;
              s += 4;
              d += 4;
            }
            break;
          }
          case Packed8Mode::ARGB: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[1];
              d[1] = s[2];
              d[2] = s[3];
              d[3] = 255;
              s += 4;
              d += 4;
            }
            break;
          }
          case Packed8Mode::ABGR: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[3];
              d[1] = s[2];
              d[2] = s[1];
              d[3] = 255;
              s += 4;
              d += 4;
            }
            break;
          }
          case Packed8Mode::RGB: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[0];
              d[1] = s[1];
              d[2] = s[2];
              d[3] = 255;
              s += 3;
              d += 4;
            }
            break;
          }
          case Packed8Mode::BGR: {
            for (int x = 0; x < w; ++x) {
              d[0] = s[2];
              d[1] = s[1];
              d[2] = s[0];
              d[3] = 255;
              s += 3;
              d += 4;
            }
            break;
          }
          case Packed8Mode::Unsupported: {
            break;
          }
        }
      }
    }

    // Timestamp best-effort
    if (GST_BUFFER_PTS_IS_VALID(buffer)) {
      out->pts_ns = (uint64_t)GST_BUFFER_PTS(buffer);
    }

    gst_video_frame_unmap(&vframe);
    gst_sample_unref(sample);

    if (out->pts_ns > 0) {
      const uint64_t lastPts = self->m_impl->lastPtsNs.load();
      const uint64_t frameNs = self->m_impl->frameDurationNs.load();
      if (frameNs > 0 && lastPts > 0 && out->pts_ns > lastPts) {
        const uint64_t delta = out->pts_ns - lastPts;
        if (delta > frameNs + frameNs / 2) {
          uint64_t missing = delta / frameNs;
          if (missing > 0) missing -= 1;
          if (missing > 0) self->m_impl->framesDropped.fetch_add(missing);
        }
      }
      self->m_impl->lastPtsNs.store(out->pts_ns);

      if (self->m_impl->pipeline) {
        GstClock* clock = gst_element_get_clock(self->m_impl->pipeline);
        if (clock) {
          const GstClockTime now = gst_clock_get_time(clock);
          const GstClockTime base = gst_element_get_base_time(self->m_impl->pipeline);
          gst_object_unref(clock);
          if (now > base + out->pts_ns) {
            const uint64_t latencyNs = now - base - out->pts_ns;
            const int64_t latencyUs = (int64_t)(latencyNs / 1000);
            self->m_impl->lastLatencyUs.store(latencyUs);
            int64_t prev = self->m_impl->avgLatencyUs.load();
            if (prev <= 0) prev = latencyUs;
            else prev = (prev * 9 + latencyUs) / 10;
            self->m_impl->avgLatencyUs.store(prev);
          }
        }
      }
    }

    {
      std::lock_guard<std::mutex> lk(self->m_impl->mtx);
      self->m_impl->latest = out;
    }
    self->m_framesReceived.fetch_add(1);
    return GST_FLOW_OK;
  }
};

static void EnsureGstInitOnce() {
  static std::once_flag once;
  std::call_once(once, [](){
    int argc = 0;
    char** argv = nullptr;
    gst_init(&argc, &argv);
  });
}

enum UriDecoderPolicy : guint { SoftwareJpegAvailable = 1u, SoftwareOnly = 2u };

static gint SelectUriDecoder(GstElement*, GstPad*, GstCaps* caps, GstElementFactory* factory, gpointer policy) {
  // GstAutoplugSelectResult is internal to the GStreamer playback plugin.
  constexpr gint tryFactory = 0;
  constexpr gint skipFactory = 2;
  const char* name = gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory));
  const auto flags = GPOINTER_TO_UINT(policy);
  // Jetson's legacy factories do not advertise the Hardware class. The MJPEG
  // decoder can run out of ring buffers with three simultaneous file streams.
  if (g_strcmp0(name, "nvjpegdec") == 0 && flags) return skipFactory;
  if (g_strcmp0(name, "nvv4l2decoder") == 0) {
    if (flags & SoftwareOnly) return skipFactory;
    if (flags & SoftwareJpegAvailable) {
      for (guint i = 0; i < gst_caps_get_size(caps); ++i) {
        if (gst_structure_has_name(gst_caps_get_structure(caps, i), "image/jpeg")) return skipFactory;
      }
    }
  }
  return tryFactory;
}

GstVideoSource::GstVideoSource() : m_impl(std::make_unique<Impl>()) {}
GstVideoSource::~GstVideoSource() { Stop(); }

bool GstVideoSource::Start(const std::string& pipelineDesc, std::string* outError) {
  Stop();
  EnsureGstInitOnce();

  if (pipelineDesc.empty()) {
    if (outError) *outError = "Empty pipeline (use TestPattern mode in UI).";
    return false;
  }

  GError* err = nullptr;
  GstElement* pipeline = gst_parse_launch(pipelineDesc.c_str(), &err);
  if (err || !pipeline) {
    if (outError) {
      std::ostringstream ss;
      ss << "gst_parse_launch failed";
      if (err && err->message) ss << ": " << err->message;
      *outError = ss.str();
    }
    if (err) g_error_free(err);
    if (pipeline) gst_object_unref(pipeline);
    return false;
  }

  GstElement* sinkElem = GST_IS_PIPELINE(pipeline) ? gst_bin_get_by_name(GST_BIN(pipeline), "sink") : nullptr;
  if (!sinkElem || !GST_IS_APP_SINK(sinkElem)) {
    if (outError) *outError = "Pipeline must contain appsink named 'sink'.";
    if (sinkElem) gst_object_unref(sinkElem);
    gst_object_unref(pipeline);
    return false;
  }

  GstAppSink* appsink = GST_APP_SINK(sinkElem);

  if (auto* uriDecoder = gst_bin_get_by_name(GST_BIN(pipeline), "cir_uri_decoder")) {
    auto* factory = gst_element_get_factory(uriDecoder);
    if (factory && g_strcmp0(gst_plugin_feature_get_name(GST_PLUGIN_FEATURE(factory)), "uridecodebin") == 0) {
      auto* jpeg = gst_element_factory_find("jpegdec");
      gboolean softwareDecoders = FALSE;
      g_object_get(uriDecoder, "force-sw-decoders", &softwareDecoders, nullptr);
      const guint policy = (jpeg ? SoftwareJpegAvailable : 0u) | (softwareDecoders ? SoftwareOnly : 0u);
      if (jpeg) gst_object_unref(jpeg);
      if (policy) g_signal_connect(uriDecoder, "autoplug-select", G_CALLBACK(SelectUriDecoder), GUINT_TO_POINTER(policy));
    }
    gst_object_unref(uriDecoder);
  }

  gst_app_sink_set_max_buffers(appsink, 1);
  gst_app_sink_set_drop(appsink, TRUE);
  gst_app_sink_set_emit_signals(appsink, FALSE);

  GstAppSinkCallbacks callbacks{};
  callbacks.new_sample = &Impl::OnNewSample;
  gst_app_sink_set_callbacks(appsink, &callbacks, this, nullptr);

  m_impl->pipeline = pipeline;
  m_impl->appsink = appsink;
  m_framesReceived.store(0);
  m_impl->framesDropped.store(0);
  m_impl->lastLatencyUs.store(0);
  m_impl->avgLatencyUs.store(0);
  m_impl->lastPtsNs.store(0);
  m_impl->frameDurationNs.store(0);
  {
    std::lock_guard<std::mutex> lk(m_impl->msgMutex);
    m_impl->errors.clear();
    m_impl->warnings.clear();
  }

  if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
    if (outError) *outError = "Failed to set pipeline to PLAYING.";
    Stop();
    return false;
  }

  m_impl->bus = gst_element_get_bus(pipeline);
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

  m_running.store(true);
  return true;
}

void GstVideoSource::Stop() {
  if (!m_impl) return;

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
    // appsink element ref was obtained via get_by_name; unref it separately.
    if (m_impl->appsink) {
      gst_object_unref(GST_OBJECT(m_impl->appsink));
      m_impl->appsink = nullptr;
    }
    gst_object_unref(GST_OBJECT(m_impl->pipeline));
    m_impl->pipeline = nullptr;
  }

  {
    std::lock_guard<std::mutex> lk(m_impl->mtx);
    m_impl->latest.reset();
  }

  m_running.store(false);
}

GstVideoSource::StreamStats GstVideoSource::GetStats() const {
  StreamStats s;
  s.frames_received = m_framesReceived.load();
  if (!m_impl) return s;
  s.frames_dropped = m_impl->framesDropped.load();
  s.last_latency_ms = (double)m_impl->lastLatencyUs.load() / 1000.0;
  s.avg_latency_ms = (double)m_impl->avgLatencyUs.load() / 1000.0;
  return s;
}

bool GstVideoSource::PopLastError(std::string* out) {
  if (!m_impl || !out) return false;
  std::lock_guard<std::mutex> lk(m_impl->msgMutex);
  if (m_impl->errors.empty()) return false;
  *out = m_impl->errors.front();
  m_impl->errors.pop_front();
  return true;
}

bool GstVideoSource::PopLastWarning(std::string* out) {
  if (!m_impl || !out) return false;
  std::lock_guard<std::mutex> lk(m_impl->msgMutex);
  if (m_impl->warnings.empty()) return false;
  *out = m_impl->warnings.front();
  m_impl->warnings.pop_front();
  return true;
}

VideoFramePtr GstVideoSource::LatestFrame() const {
  if (!m_impl) return nullptr;
  std::lock_guard<std::mutex> lk(m_impl->mtx);
  return m_impl->latest;
}

} // namespace cir::video
