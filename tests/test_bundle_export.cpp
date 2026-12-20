#include <cir/ProjectIO.hpp>
#include <iostream>
#include <filesystem>
#include <cstdlib>

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

int main() {
  const auto repoRoot = std::filesystem::path(__FILE__).parent_path().parent_path();
  const auto projectDir = repoRoot / "assets" / "sample_projects" / "flat_demo.cir";

  const auto bundleDir = std::filesystem::temp_directory_path() / "cir_bundle_test";
  std::error_code ec;
  std::filesystem::remove_all(bundleDir, ec);
  std::filesystem::create_directories(bundleDir, ec);

  cir::Project project = cir::ProjectIO::LoadFromDir(projectDir);
  project.preview_horizontal_overlap = 0.15f;
  auto& channel = project.channels.at(0);
  channel.output.screen_index = 2;
  channel.output.fullscreen = true;
  channel.video_input.uri_or_path = "/dev/video2";
  channel.blend.adaptive.enabled = true;
  channel.color.M[1] = 0.125f;
  auto report = cir::ProjectIO::ExportRuntimeBundle(projectDir, project, bundleDir);

  require(std::filesystem::exists(bundleDir / "project.cir.json"), "bundle config missing");
  require(report.missing_files.empty(), "bundle missing files");

  const auto exported = cir::ProjectIO::LoadFromDir(bundleDir);
  require(exported.preview_horizontal_overlap == project.preview_horizontal_overlap,
          "horizontal preview overlap changed on reload");
  const auto& saved = exported.channels.at(0);
  require(saved.output.screen_index == 2 && saved.output.fullscreen, "output binding changed on reload");
  require(saved.video_input.uri_or_path == channel.video_input.uri_or_path, "video source changed on reload");
  require(saved.mesh.grid_w == channel.mesh.grid_w && saved.mesh.grid_h == channel.mesh.grid_h,
          "mesh grid changed on reload");
  require(saved.blend.adaptive.enabled, "adaptive blend changed on reload");
  require(saved.color.M[1] == channel.color.M[1], "color matrix changed on reload");

  project.project_name = "Updated bundle";
  const auto configPath = cir::ProjectIO::ProjectJsonPath(bundleDir);
  const auto privatePermissions = std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
  std::filesystem::permissions(configPath, privatePermissions);
  cir::ProjectIO::SaveToDir(bundleDir, project);
  require(cir::ProjectIO::LoadFromDir(bundleDir).project_name == project.project_name,
          "existing project could not be replaced and reloaded");
  require(std::filesystem::status(configPath).permissions() == privatePermissions,
          "atomic save changed existing file permissions");

  if (!project.channels.empty()) {
    const auto& ch = project.channels[0];
    require(std::filesystem::exists(bundleDir / ch.mesh.path), "mesh missing in bundle");
    if (!ch.blend.path.empty()) {
      require(std::filesystem::exists(bundleDir / ch.blend.path), "blend mask missing in bundle");
    }
  }

  std::filesystem::remove_all(bundleDir, ec);
  std::cout << "bundle export OK\n";
  return 0;
}
