#pragma once
#include "cir/Types.hpp"
#include "cir/Mesh.hpp"
#include <filesystem>

namespace cir {

class MeshGenerator {
public:
  static Mesh GenerateDefault(const Project& proj, const Channel& ch);
  static Mesh GenerateAndSaveDefault(const std::filesystem::path& projectDir,
                                     const Project& proj,
                                     const Channel& ch);
};

} // namespace cir
