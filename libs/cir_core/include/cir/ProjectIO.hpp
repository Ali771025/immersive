#pragma once
#include <filesystem>
#include "cir/Types.hpp"

namespace cir {

class ProjectIO {
public:
  static constexpr const char* kProjectJsonName = "project.cir.json";
  static constexpr int kSchemaVersion = 2;

  struct BundleReport {
    std::filesystem::path output_dir;
    std::vector<std::filesystem::path> copied_files;
    std::vector<std::filesystem::path> missing_files;
  };

  static Project LoadFromDir(const std::filesystem::path& projectDir);
  static void SaveToDir(const std::filesystem::path& projectDir, const Project& project);
  static BundleReport ExportRuntimeBundle(const std::filesystem::path& projectDir,
                                          const Project& project,
                                          const std::filesystem::path& bundleDir);

  static std::filesystem::path ProjectJsonPath(const std::filesystem::path& projectDir);
  static void EnsureProjectFolders(const std::filesystem::path& projectDir, const Project& project);

  static void ValidateOrThrow(const Project& project);
};

} // namespace cir
