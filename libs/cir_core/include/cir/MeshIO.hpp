#pragma once
#include <filesystem>
#include "cir/Mesh.hpp"

namespace cir {

class MeshIO {
public:
  static Mesh Load(const std::filesystem::path& path);
  static void Save(const std::filesystem::path& path, const Mesh& mesh);
};

} // namespace cir
