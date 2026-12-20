#include "MultiPreviewWidget.hpp"
#include "WarpView.hpp"

#include <cir/MeshGenerator.hpp>
#include <cir/MeshIO.hpp>
#include <cir/ProjectIO.hpp>
#include <cir/video/PipelineBuilder.hpp>
#include <gst/gst.h>

#include <QApplication>
#include <QElapsedTimer>
#include <QPainter>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QThread>
#include <QEventLoop>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {

constexpr int kTileWidth = 481;
constexpr int kTileHeight = 272;
constexpr int kOverlap = 72;
constexpr int kStep = kTileWidth - kOverlap;
constexpr int kCanvasWidth = kTileWidth + 2 * kStep;
constexpr int kPadX = 25;
constexpr int kPadY = 16;

void require(bool condition, const char* message) {
  if (!condition) throw std::runtime_error(message);
}

QString fileName(const std::filesystem::path& path) {
  return QString::fromStdString(path.string());
}

void save(const QImage& image, const std::filesystem::path& path) {
  require(image.save(fileName(path)), "Could not write validation image");
}

QImage makeReference() {
  QImage image(kCanvasWidth, kTileHeight, QImage::Format_RGB32);
  for (int y = 0; y < image.height(); ++y) {
    auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
    for (int x = 0; x < image.width(); ++x) {
      // Colored gradients with a fine checker to expose missing high frequencies in both seams.
      const int detail = ((x / 2 + y / 2) % 2) * 55;
      row[x] = qRgb(28 + (x * 114) / kCanvasWidth + detail,
                    38 + (y * 130) / kTileHeight + detail,
                    48 + ((x + 2 * y) % 200) / 2 + detail);
    }
  }

  QPainter painter(&image);
  painter.setPen(QPen(QColor(241, 238, 219), 2));
  for (int x = 0; x < image.width(); x += 64) painter.drawLine(x, 0, x, image.height());
  for (int y = 0; y < image.height(); y += 48) painter.drawLine(0, y, image.width(), y);
  painter.setFont(QFont("Sans Serif", 16, QFont::Bold));
  const std::array<QColor, 3> labels{QColor(43, 82, 147), QColor(37, 112, 82), QColor(155, 81, 45)};
  for (int i = 0; i < 3; ++i) {
    const QRect tag(i * kStep + 104, 22 + 55 * i, 232, 34);
    painter.fillRect(tag, labels[i]);
    painter.drawText(tag, Qt::AlignCenter, QString("P%1   TOP  ↑").arg(i));
  }
  return image;
}

QImage makeMask(int index) {
  QImage mask(kTileWidth, kTileHeight, QImage::Format_Grayscale8);
  mask.fill(255);
  for (int y = 0; y < kTileHeight; ++y) {
    auto* row = mask.scanLine(y);
    for (int x = 0; x < kOverlap; ++x) {
      const auto rising = static_cast<uchar>(std::lround(255.0 * x / (kOverlap - 1)));
      if (index > 0) row[x] = rising;
      if (index < 2) row[kStep + x] = 255 - rising;
    }
  }
  return mask;
}

struct Fixture {
  cir::Project project;
  QImage reference = makeReference();
  std::array<cir::Mesh, 3> meshes;
  std::array<QImage, 3> masks;
};

Fixture createFixture(const std::filesystem::path& dir) {
  Fixture fixture;
  fixture.project.project_name = "Three-projector Warp and Blend validation";
  fixture.project.preview_horizontal_overlap = static_cast<float>(kOverlap) / kTileWidth;
  for (int i = 0; i < 3; ++i) {
    cir::Channel channel;
    channel.id = "P" + std::to_string(i);
    channel.output.width = kTileWidth;
    channel.output.height = kTileHeight;
    channel.mesh.path = "channels/" + channel.id + "/warp_mesh.bin";
    channel.blend.path = "channels/" + channel.id + "/blend_mask.png";
    auto mesh = cir::MeshGenerator::GenerateDefault(fixture.project, channel);
    QImage input = fixture.reference.copy(kStep * i, 0, kTileWidth, kTileHeight);
    if (i < 2) {
      input = input.mirrored(i == 0, i == 1);
      for (auto& vertex : mesh.vertices) {
        if (i == 0) vertex.u = 1.0f - vertex.u;
        if (i == 1) vertex.v = 1.0f - vertex.v;
      }
    } else {
      QImage padded(kTileWidth + 2 * kPadX, kTileHeight + 2 * kPadY, QImage::Format_RGB32);
      padded.fill(QColor(244, 24, 177));
      {
        QPainter painter(&padded);
        painter.drawImage(kPadX, kPadY, input);
      }
      input = std::move(padded);
      for (auto& vertex : mesh.vertices) {
        vertex.u = (kPadX + kTileWidth * vertex.u) / input.width();
        vertex.v = (kPadY + kTileHeight * vertex.v) / input.height();
      }
    }

    fixture.meshes[i] = mesh;
    fixture.masks[i] = makeMask(i);
    cir::MeshIO::Save(dir / channel.mesh.path, mesh);
    save(fixture.masks[i], dir / channel.blend.path);
    save(input, dir / "channels" / channel.id / "test_input.png");
    fixture.project.channels.push_back(std::move(channel));
  }
  cir::ProjectIO::SaveToDir(dir, fixture.project);
  save(fixture.reference, dir / "reference.png");
  return fixture;
}

void processFor(int milliseconds) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < milliseconds) {
    QApplication::processEvents(QEventLoop::AllEvents, 5);
    QThread::msleep(3);
  }
  QApplication::processEvents();
}

using Video = std::shared_ptr<cir::video::GstVideoSource>;

Video startSource(const std::string& pipeline) {
  auto video = std::make_shared<cir::video::GstVideoSource>();
  std::string error;
  if (!video->Start(pipeline, &error)) throw std::runtime_error(error);
  return video;
}

Video openImage(const std::filesystem::path& path) {
  gchar* quoted = g_strescape(path.c_str(), nullptr);
  const std::string pipeline = std::string("filesrc location=\"") + quoted +
      "\" ! pngdec ! videoconvert ! video/x-raw,format=RGBA ! appsink name=sink sync=false";
  g_free(quoted);
  return startSource(pipeline);
}

bool hasElement(const char* name) {
  auto* factory = gst_element_factory_find(name);
  if (!factory) return false;
  gst_object_unref(factory);
  return true;
}

void waitForImages(const std::vector<Video>& videos) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < 5000) {
    bool ready = true;
    for (const auto& video : videos) {
      std::string error;
      if (video->PopLastError(&error)) throw std::runtime_error(error);
      ready = ready && video->LatestFrame() != nullptr;
    }
    if (ready) return;
    processFor(15);
  }
  throw std::runtime_error("Three decoded inputs did not start");
}

void checkMotionJpeg(const std::filesystem::path& dir) {
  if (!hasElement("jpegenc") || !hasElement("jpegdec") || !hasElement("avimux")) {
    std::cout << "MJPEG playback check skipped because a codec or muxer is missing\n";
    return;
  }

  const auto clip = dir / "mjpeg playback.avi";
  gchar* escaped = g_strescape(clip.c_str(), nullptr);
  const std::string pipeline = std::string("videotestsrc pattern=ball num-buffers=60 ! ") +
      "video/x-raw,format=I420,width=1280,height=720,framerate=30/1 ! jpegenc ! avimux ! "
      "filesink location=\"" + escaped + "\"";
  g_free(escaped);
  auto* writer = gst_parse_launch(pipeline.c_str(), nullptr);
  require(writer != nullptr, "Could not construct MJPEG fixture writer");
  auto* bus = gst_element_get_bus(writer);
  gst_element_set_state(writer, GST_STATE_PLAYING);
  auto* result = gst_bus_timed_pop_filtered(bus, 5 * GST_SECOND,
      static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR));
  const bool written = result && GST_MESSAGE_TYPE(result) == GST_MESSAGE_EOS;
  if (result) gst_message_unref(result);
  gst_element_set_state(writer, GST_STATE_NULL);
  gst_object_unref(bus);
  gst_object_unref(writer);
  require(written, "Could not encode MJPEG fixture");

  cir::video::SourceConfig file;
  file.type = cir::video::SourceType::File;
  file.uri_or_path = clip.string();
  file.prefer_nvidia = hasElement("nvvidconv");
  std::vector<Video> readers;
  for (int i = 0; i < 3; ++i) readers.push_back(startSource(cir::video::BuildPipeline(file)));
  waitForImages(readers);
  processFor(800);
  for (const auto& reader : readers) {
    std::string error;
    if (reader->PopLastError(&error)) throw std::runtime_error(error);
    require(reader->FramesReceived() >= 18, "A simultaneous MJPEG file stalled during playback");
  }
  std::cout << "Three simultaneous MJPEG files decoded successfully\n";
}

struct Error {
  double mean = 0.0;
  int maximum = 0;
};

Error compare(const QImage& actual, const QImage& reference, const QRect& region) {
  require(!actual.isNull() && actual.size() == reference.size(), "Unexpected framebuffer size");
  const auto a = actual.convertToFormat(QImage::Format_RGB32);
  const auto b = reference.convertToFormat(QImage::Format_RGB32);
  long long sum = 0;
  int maximum = 0;
  for (int y = region.top(); y <= region.bottom(); ++y) {
    const auto* lineA = reinterpret_cast<const QRgb*>(a.constScanLine(y));
    const auto* lineB = reinterpret_cast<const QRgb*>(b.constScanLine(y));
    for (int x = region.left(); x <= region.right(); ++x) {
      const auto pa = lineA[x];
      const auto pb = lineB[x];
      const int red = std::abs(qRed(pa) - qRed(pb));
      const int green = std::abs(qGreen(pa) - qGreen(pb));
      const int blue = std::abs(qBlue(pa) - qBlue(pb));
      sum += red + green + blue;
      maximum = std::max({maximum, red, green, blue});
    }
  }
  return {static_cast<double>(sum) / (3.0 * region.width() * region.height()), maximum};
}

QImage expectedTile(const Fixture& fixture, int index) {
  QImage image = fixture.reference.copy(kStep * index, 0, kTileWidth, kTileHeight);
  for (int y = 0; y < image.height(); ++y) {
    auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
    const auto* mask = fixture.masks[index].constScanLine(y);
    for (int x = 0; x < image.width(); ++x) {
      const int w = mask[x];
      const auto pixel = row[x];
      row[x] = qRgb((qRed(pixel) * w + 127) / 255, (qGreen(pixel) * w + 127) / 255,
                    (qBlue(pixel) * w + 127) / 255);
    }
  }
  return image;
}

void checkCompositor(runtime_player::MultiPreviewWidget& preview, const Fixture& fixture,
                     const std::filesystem::path& dir, const char* mode, double maximumSeamMean) {
  const auto image = preview.grabFramebuffer();
  save(image, dir / (std::string("composite-") + mode + ".png"));
  const auto full = compare(image, fixture.reference, fixture.reference.rect());
  const auto left = compare(image, fixture.reference, QRect(kStep, 0, kOverlap, kTileHeight));
  const auto right = compare(image, fixture.reference, QRect(2 * kStep, 0, kOverlap, kTileHeight));
  std::cout << mode << " mean RGB error: full=" << full.mean
            << " P0/P1=" << left.mean << " P1/P2=" << right.mean << '\n';
  require(full.mean <= maximumSeamMean && left.mean <= maximumSeamMean && right.mean <= maximumSeamMean,
          "Composite error exceeded tolerance in the image or an overlap");
}

void checkSingleCameraSample(const std::filesystem::path& dir, const QImage& testImage) {
  const auto projectDir = std::filesystem::path(__FILE__).parent_path().parent_path() /
                          "assets/sample_projects/single_usb_three_virtual_outputs.cir";
  const auto project = cir::ProjectIO::LoadFromDir(projectDir);
  require(project.channels.size() == 3 && project.preview_horizontal_overlap.has_value(),
          "Single-camera sample must provide three overlapping outputs");
  for (const auto& channel : project.channels) {
    require(channel.video_input.uri_or_path == project.channels.front().video_input.uri_or_path,
            "Single-camera sample requested multiple input devices");
  }

  const auto reference = testImage.scaled(1280, 720, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  const auto sourceFile = dir / "single-camera-reference.png";
  save(reference, sourceFile);
  const auto source = openImage(sourceFile);
  const std::vector<Video> inputs{source, source, source};
  waitForImages(inputs);

  runtime_player::MultiPreviewWidget preview;
  preview.setFixedSize(reference.size());
  preview.setProjectData(projectDir, project.channels, {true, true, true}, project.preview_horizontal_overlap);
  preview.setVideoSources(inputs);
  preview.setTestPatternEnabled(false);
  preview.show();
  processFor(90);
  const auto actual = preview.grabFramebuffer();
  const auto full = compare(actual, reference, reference.rect());
  const auto left = compare(actual, reference, QRect(400, 0, 80, 720));
  const auto right = compare(actual, reference, QRect(800, 0, 80, 720));
  std::cout << "Single source, three output crops: full=" << full.mean
            << " left seam=" << left.mean << " right seam=" << right.mean << '\n';
  require(full.maximum <= 2 && left.mean < 0.6 && right.mean < 0.6,
          "Single-camera sample did not reconstruct its source across the output boundaries");

  preview.setFixedSize(1440, 720);
  preview.setSeparateOutputs(true);
  processFor(50);
  const auto separate = preview.grabFramebuffer();
  require(separate.size() == QSize(1440, 720), "Unexpected virtual output canvas size");
  for (int i = 0; i < 3; ++i) {
    const auto panel = separate.copy(i * 480, 0, 480, 720);
    const auto crop = reference.copy(i * 400, 0, 480, 720);
    require(compare(panel, crop, crop.rect()).maximum <= 2,
            "Separate preview introduced a gap or dimmed the edges of a camera crop");
  }
}

void run(const std::filesystem::path& dir) {
  const auto fixture = createFixture(dir);
  const auto& project = fixture.project;
  std::vector<Video> inputs;
  for (const auto& channel : project.channels) {
    inputs.push_back(openImage(dir / "channels" / channel.id / "test_input.png"));
  }
  waitForImages(inputs);

  for (int i = 0; i < 3; ++i) {
    runtime_player::WarpView view;
    view.resize(kTileWidth, kTileHeight);
    view.setMesh(fixture.meshes[i]);
    view.setBlendMask(fixture.masks[i]);
    view.setVideoSource(inputs[i]);
    view.setTestPatternEnabled(false);
    view.show();
    processFor(70);
    require(view.isValid(), "Could not create WarpView OpenGL context");
    const auto snapshot = view.grabFramebuffer();
    save(snapshot, dir / ("warped-P" + std::to_string(i) + ".png"));
    const auto expected = expectedTile(fixture, i);
    const auto error = compare(snapshot, expected, expected.rect());
    std::cout << "Warp P" << i << " mean RGB error=" << error.mean
              << " max=" << error.maximum << '\n';
    require(error.mean < 0.6 && error.maximum <= 3, "Warp channel or blend mask disagrees with reference");

    if (i == 1) {
      QImage zeroMask(kTileWidth, kTileHeight, QImage::Format_Grayscale8);
      zeroMask.fill(0);
      view.setBlendMask(zeroMask);
      QImage black(expected.size(), QImage::Format_RGB32);
      black.fill(Qt::black);
      require(compare(view.grabFramebuffer(), black, black.rect()).maximum == 0,
              "An all-zero blend mask must keep its channel dark");
    }
  }

  runtime_player::MultiPreviewWidget preview;
  preview.setFixedSize(kCanvasWidth, kTileHeight);
  preview.setProjectData(dir, project.channels, {true, true, true}, project.preview_horizontal_overlap);
  preview.setVideoSources(inputs);
  preview.setTestPatternEnabled(false);
  preview.show();
  processFor(90);
  require(preview.isValid(), "Could not create MultiPreview OpenGL context");
  checkCompositor(preview, fixture, dir, "simple", 0.6);

  auto multiband = project.channels;
  for (auto& channel : multiband) channel.blend.mode = "multiband";
  preview.updateChannels(multiband, {true, true, true});
  processFor(90);
  checkCompositor(preview, fixture, dir, "multiband", 2.0);

  preview.setVideoSources({inputs[0], nullptr, inputs[2]});
  const auto missing = preview.grabFramebuffer();
  const QRect centerOnly(kStep + kOverlap, 0, kTileWidth - 2 * kOverlap, kTileHeight);
  QImage black(fixture.reference.size(), QImage::Format_RGB32);
  black.fill(Qt::black);
  require(compare(missing, black, centerOnly).maximum == 0,
          "A missing channel exposed a test pattern or the previous frame");

  const std::array<const char*, 3> colors{"0xff35bed8", "0xffffba66", "0xfff497c0"};
  std::vector<Video> live;
  for (const auto* color : colors) {
    live.push_back(startSource(std::string("videotestsrc is-live=true pattern=ball foreground-color=") +
      color + " background-color=0xff20344e ! video/x-raw,format=RGBx,width=1920,height=1080,framerate=30/1"
              " ! appsink name=sink sync=false"));
  }
  preview.setVideoSources(live);
  waitForImages(live);
  const auto first = preview.grabFramebuffer();
  std::array<uint64_t, 3> baseline{};
  for (size_t i = 0; i < live.size(); ++i) baseline[i] = live[i]->FramesReceived();
  int displayFrames = 0;
  QObject::connect(&preview, &QOpenGLWidget::frameSwapped, [&] { ++displayFrames; });
  QElapsedTimer timer;
  timer.start();
  processFor(4000);
  const double seconds = timer.elapsed() / 1000.0;
  const auto last = preview.grabFramebuffer();
  save(last, dir / "composite-live.png");
  require(first != last, "The preview did not change during the video run");
  for (size_t i = 0; i < live.size(); ++i) {
    const double fps = (live[i]->FramesReceived() - baseline[i]) / seconds;
    std::cout << "1080p video P" << i << ": " << fps << " frames/s\n";
    require(fps >= 28.0, "A 1080p input did not sustain near its 30 FPS rate");
    require(live[i]->GetStats().frames_dropped == 0, "A 1080p input skipped source timestamps");
  }
  std::cout << "Composite present rate: " << displayFrames / seconds << " frames/s\n";
  require(displayFrames / seconds >= 25.0, "Composite did not sustain near-real-time rendering");
  preview.setVideoSources({});
  preview.hide();
  live.clear();
  checkMotionJpeg(dir);
  checkSingleCameraSample(dir, fixture.reference);
}

} // namespace

int main(int argc, char** argv) {
  if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY")) {
    std::cout << "A desktop OpenGL context is required\n";
    return 77;
  }
  if (qEnvironmentVariableIsSet("DISPLAY")) qputenv("QT_QPA_PLATFORM", "xcb");
  gst_init(nullptr, nullptr);
  for (const auto* element : {"pngdec", "videotestsrc"}) {
    if (!hasElement(element)) {
      std::cout << "Required GStreamer element absent: " << element << '\n';
      return 77;
    }
  }

  QSurfaceFormat format;
  format.setRenderableType(QSurfaceFormat::OpenGLES);
  format.setVersion(3, 0);
  QSurfaceFormat::setDefaultFormat(format);
  QApplication app(argc, argv);
  QTemporaryDir temporary;
  try {
    require(temporary.isValid(), "Could not create a temporary validation directory");
    const auto configuredDir = qgetenv("CIR_WARP_BLEND_OUTPUT");
    const std::filesystem::path dir(configuredDir.isEmpty() ? temporary.path().toStdString() :
                                                           configuredDir.toStdString());
    std::filesystem::create_directories(dir);
    run(dir);
  } catch (const std::exception& e) {
    std::cerr << "TEST FAILED: " << e.what() << '\n';
    return 2;
  }
}
