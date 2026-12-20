#include "cir/MeshIO.hpp"
#include <fstream>
#include <stdexcept>
#include <cstring>
#include <limits>

namespace cir {

static constexpr char kMagic[4] = {'C','I','R','W'};

Mesh MeshIO::Load(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) throw std::runtime_error("MeshIO: failed to open " + path.string());

  char magic[4];
  in.read(magic, 4);
  if (in.gcount() != 4 || std::memcmp(magic, kMagic, 4) != 0) {
    throw std::runtime_error("MeshIO: bad magic in " + path.string());
  }

  uint16_t gw=0, gh=0;
  in.read(reinterpret_cast<char*>(&gw), sizeof(gw));
  in.read(reinterpret_cast<char*>(&gh), sizeof(gh));
  if (!in.good()) throw std::runtime_error("MeshIO: bad header in " + path.string());

  Mesh mesh;
  mesh.grid_w = (int)gw;
  mesh.grid_h = (int)gh;
  if (mesh.grid_w < 2 || mesh.grid_h < 2) throw std::runtime_error("MeshIO: invalid grid in " + path.string());

  const size_t n = (size_t)mesh.grid_w * (size_t)mesh.grid_h;
  const auto bytes = static_cast<std::streamoff>(n * sizeof(MeshVertex));
  const auto dataStart = in.tellg();
  in.seekg(0, std::ios::end);
  if (!in || in.tellg() - dataStart < bytes) {
    throw std::runtime_error("MeshIO: truncated data in " + path.string());
  }
  in.seekg(dataStart);
  mesh.vertices.resize(n);

  in.read(reinterpret_cast<char*>(mesh.vertices.data()), bytes);
  if (!in.good()) throw std::runtime_error("MeshIO: truncated data in " + path.string());

  return mesh;
}

void MeshIO::Save(const std::filesystem::path& path, const Mesh& mesh) {
  if (!mesh.Valid()) throw std::runtime_error("MeshIO: cannot save invalid mesh");
  if (mesh.grid_w > std::numeric_limits<uint16_t>::max() ||
      mesh.grid_h > std::numeric_limits<uint16_t>::max()) {
    throw std::runtime_error("MeshIO: grid dimensions exceed the file format");
  }

  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  if (!out.is_open()) throw std::runtime_error("MeshIO: failed to write " + path.string());

  out.write(kMagic, 4);
  uint16_t gw = (uint16_t)mesh.grid_w;
  uint16_t gh = (uint16_t)mesh.grid_h;
  out.write(reinterpret_cast<const char*>(&gw), sizeof(gw));
  out.write(reinterpret_cast<const char*>(&gh), sizeof(gh));

  out.write(reinterpret_cast<const char*>(mesh.vertices.data()),
            (std::streamsize)(mesh.vertices.size() * sizeof(MeshVertex)));

  out.close();
  if (!out) throw std::runtime_error("MeshIO: write failed " + path.string());
}

} // namespace cir
