#include <cir/video/GstVideoSource.hpp>
#include <cir/video/PipelineBuilder.hpp>
#include <iostream>
#include <cstdlib>
#include <chrono>
#include <thread>

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

static int envInt(const char* name, int def) {
  const char* v = std::getenv(name);
  if (!v || !*v) return def;
  return std::atoi(v);
}

static double envDouble(const char* name, double def) {
  const char* v = std::getenv(name);
  if (!v || !*v) return def;
  return std::atof(v);
}

int main() {
  cir::video::GstVideoSource src;
  std::string err;
  require(!src.Start("fakesrc ! fakesink name=sink", &err), "non-appsink element accepted as video sink");
  require(!err.empty(), "invalid video sink did not return an error");

  cir::video::SourceConfig file;
  file.type = cir::video::SourceType::File;
  file.uri_or_path = "sample #1.avi";
  const auto filePipeline = cir::video::BuildPipeline(file);
  require(filePipeline.find("%20%231.avi") != std::string::npos, "local filename was not escaped");
  require(filePipeline.find("sync=true") != std::string::npos, "file playback was not paced");

  const char* pipeline = std::getenv("CIR_PERF_PIPELINE");
  if (!pipeline || !*pipeline) {
    std::cout << "CIR_PERF_PIPELINE not set; perf test skipped.\n";
    return 0;
  }

  const int seconds = envInt("CIR_PERF_SECONDS", 3);
  const double minFps = envDouble("CIR_PERF_FPS_MIN", 30.0);

  if (!src.Start(pipeline, &err)) {
    std::cerr << "Failed to start pipeline: " << err << "\n";
    return 2;
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(300));

  const auto start = std::chrono::steady_clock::now();
  const uint64_t f0 = src.FramesReceived();

  std::this_thread::sleep_for(std::chrono::seconds(seconds));

  const auto end = std::chrono::steady_clock::now();
  const uint64_t f1 = src.FramesReceived();
  src.Stop();

  const double elapsed = std::chrono::duration<double>(end - start).count();
  const double fps = elapsed > 0.0 ? (double)(f1 - f0) / elapsed : 0.0;

  std::cout << "perf fps=" << fps << " min=" << minFps << " frames=" << (f1 - f0) << "\n";
  require(fps >= minFps, "fps below minimum");
  return 0;
}
