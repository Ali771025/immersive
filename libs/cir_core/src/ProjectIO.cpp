#include "cir/ProjectIO.hpp"
#include <cstdlib>
#include <fstream>
#include <stdexcept>
//#include <nlohmann/json.hpp>
#include "json.hpp"
using json = json_ns::json;


namespace cir {

static int ReadSchemaVersion(const json& j) {
  if (j.contains("schema_version")) return j.at("schema_version").get<int>();
  return 1;
}

static void MigrateProjectJson(json& j) {
  int v = ReadSchemaVersion(j);
  if (v < 1) v = 1;

  if (v == 1) {
    if (!j.contains("modified_utc")) {
      if (j.contains("created_utc")) {
        j["modified_utc"] = j.at("created_utc");
      } else {
        j["modified_utc"] = NowUtcIso8601();
      }
    }
    j["schema_version"] = ProjectIO::kSchemaVersion;
    v = ProjectIO::kSchemaVersion;
  }

  if (v != ProjectIO::kSchemaVersion) {
    throw std::runtime_error("Unsupported schema_version: " + std::to_string(v));
  }
}

static json SurfaceToJson(const Surface& s) {
  json j;
  j["type"] = ToString(s.type);
  j["notes"] = s.notes;

  json p;
  p["width_m"] = s.width_m;
  p["height_m"] = s.height_m;
  p["radius_m"] = s.radius_m;
  p["arc_deg"] = s.arc_deg;
  p["curved_axis"] = s.curved_axis;
  p["azimuth_deg"] = s.azimuth_deg;
  p["elevation_deg"] = s.elevation_deg;
  j["params"] = p;
  return j;
}

static Surface SurfaceFromJson(const json& j) {
  Surface s;
  if (!j.contains("type")) throw std::runtime_error("surface.type is missing");
  s.type = SurfaceTypeFromString(j.at("type").get<std::string>());
  if (j.contains("notes")) s.notes = j.at("notes").get<std::string>();

  if (j.contains("params")) {
    const auto& p = j.at("params");
    if (p.contains("width_m")) s.width_m = p.at("width_m").get<double>();
    if (p.contains("height_m")) s.height_m = p.at("height_m").get<double>();
    if (p.contains("radius_m")) s.radius_m = p.at("radius_m").get<double>();
    if (p.contains("arc_deg")) s.arc_deg = p.at("arc_deg").get<double>();
    if (p.contains("curved_axis")) s.curved_axis = p.at("curved_axis").get<std::string>();
    if (p.contains("azimuth_deg")) s.azimuth_deg = p.at("azimuth_deg").get<double>();
    if (p.contains("elevation_deg")) s.elevation_deg = p.at("elevation_deg").get<double>();
  }
  return s;
}

static json ContentToJson(const ContentModel& c) {
  json j;
  j["mapping"] = c.mapping;
  j["fov_deg"] = { c.fov_x_deg, c.fov_y_deg };
  return j;
}

static ContentModel ContentFromJson(const json& j) {
  ContentModel c;
  if (j.contains("mapping")) c.mapping = j.at("mapping").get<std::string>();
  if (j.contains("fov_deg") && j.at("fov_deg").is_array() && j.at("fov_deg").size() == 2) {
    c.fov_x_deg = j.at("fov_deg")[0].get<double>();
    c.fov_y_deg = j.at("fov_deg")[1].get<double>();
  }
  return c;
}



static json Vec2ToJson(const Vec2f& v) { return json::array({ v.x, v.y }); }

static Vec2f Vec2FromJson(const json& j, const Vec2f& def = {}) {
  Vec2f v = def;
  if (j.is_array() && j.size() == 2) {
    v.x = j[0].get<float>();
    v.y = j[1].get<float>();
  }
  return v;
}

static json BezierPathToJson(const BezierPath& p) {
  json j;
  j["closed"] = p.closed;
  json a = json::array();
  for (const auto& an : p.anchors) {
    json aj;
    aj["p"] = Vec2ToJson(an.p);
    aj["in"] = Vec2ToJson(an.handle_in);
    aj["out"] = Vec2ToJson(an.handle_out);
    a.push_back(aj);
  }
  j["anchors"] = a;
  return j;
}

static BezierPath BezierPathFromJson(const json& j) {
  BezierPath p;
  p.closed = j.value("closed", true);
  if (j.contains("anchors") && j.at("anchors").is_array()) {
    for (const auto& aj : j.at("anchors")) {
      BezierAnchor an;
      if (aj.contains("p")) an.p = Vec2FromJson(aj.at("p"));
      if (aj.contains("in")) an.handle_in = Vec2FromJson(aj.at("in"), an.p);
      if (aj.contains("out")) an.handle_out = Vec2FromJson(aj.at("out"), an.p);
      p.anchors.push_back(an);
    }
  }
  return p;
}

static json CoverageToJson(const CoverageShape& c) {
  json j;
  j["enabled"] = c.enabled;
  j["path"] = BezierPathToJson(c.path);
  return j;
}

static CoverageShape CoverageFromJson(const json& j) {
  CoverageShape c;
  c.enabled = j.value("enabled", false);
  if (j.contains("path")) c.path = BezierPathFromJson(j.at("path"));
  return c;
}

static json BlendGenToJson(const BlendGenerator& g) {
  json j;
  j["ramp_px"] = g.ramp_px;
  j["curve"] = g.curve;
  j["normalize"] = g.normalize;
  j["priority"] = g.priority;
  return j;
}

static BlendGenerator BlendGenFromJson(const json& j) {
  BlendGenerator g;
  if (j.contains("ramp_px")) g.ramp_px = j.at("ramp_px").get<int>();
  if (j.contains("curve")) g.curve = j.at("curve").get<std::string>();
  if (j.contains("normalize")) g.normalize = j.at("normalize").get<bool>();
  if (j.contains("priority")) g.priority = j.at("priority").get<float>();
  return g;
}

static json PhotoToJson(const PhotometricInfo& p) {
  json j;
  j["enabled"] = p.enabled;
  if (!p.gain_path.empty()) j["gain_path"] = p.gain_path;
  j["gain_min"] = p.gain_min;
  j["gain_max"] = p.gain_max;
  return j;
}

static PhotometricInfo PhotoFromJson(const json& j) {
  PhotometricInfo p;
  if (j.contains("enabled")) p.enabled = j.at("enabled").get<bool>();
  if (j.contains("gain_path")) p.gain_path = j.at("gain_path").get<std::string>();
  if (j.contains("gain_min")) p.gain_min = j.at("gain_min").get<float>();
  if (j.contains("gain_max")) p.gain_max = j.at("gain_max").get<float>();
  return p;
}

static json ColorToJson(const ColorCorrectionInfo& c) {
  json j;
  j["enabled"] = c.enabled;
  j["matrix3x3"] = {
    {c.M[0], c.M[1], c.M[2]},
    {c.M[3], c.M[4], c.M[5]},
    {c.M[6], c.M[7], c.M[8]}
  };
  j["offset"] = {c.offset[0], c.offset[1], c.offset[2]};
  if (!c.lut_path.empty()) j["lut_path"] = c.lut_path;
  if (!c.lut3d_path.empty()) j["lut3d_path"] = c.lut3d_path;
  j["lut3d_size"] = c.lut3d_size;
  return j;
}

static ColorCorrectionInfo ColorFromJson(const json& j) {
  ColorCorrectionInfo c;
  if (j.contains("enabled")) c.enabled = j.at("enabled").get<bool>();
  if (j.contains("matrix3x3") && j.at("matrix3x3").is_array() && j.at("matrix3x3").size()==3) {
    const auto& M = j.at("matrix3x3");
    for (int r=0;r<3;++r) {
      if (!M.at(r).is_array() || M.at(r).size()!=3) continue;
      c.M[r*3+0] = M.at(r).at(0).get<float>();
      c.M[r*3+1] = M.at(r).at(1).get<float>();
      c.M[r*3+2] = M.at(r).at(2).get<float>();
    }
  }
  if (j.contains("offset") && j.at("offset").is_array() && j.at("offset").size()==3) {
    c.offset[0] = j.at("offset").at(0).get<float>();
    c.offset[1] = j.at("offset").at(1).get<float>();
    c.offset[2] = j.at("offset").at(2).get<float>();
  }
  if (j.contains("lut_path")) c.lut_path = j.at("lut_path").get<std::string>();
  if (j.contains("lut3d_path")) c.lut3d_path = j.at("lut3d_path").get<std::string>();
  if (j.contains("lut3d_size")) c.lut3d_size = j.at("lut3d_size").get<int>();
  return c;
}

static json SlToJson(const StructuredLightInfo& s) {
  json j;
  if (!s.baseline_path.empty()) j["baseline_path"] = s.baseline_path;
  j["drift_threshold"] = s.drift_threshold;
  return j;
}

static StructuredLightInfo SlFromJson(const json& j) {
  StructuredLightInfo s;
  if (j.contains("baseline_path")) s.baseline_path = j.at("baseline_path").get<std::string>();
  if (j.contains("drift_threshold")) s.drift_threshold = j.at("drift_threshold").get<float>();
  return s;
}

static json AdaptiveToJson(const ContentAdaptiveBlend& a) {
  json j;
  j["enabled"] = a.enabled;
  j["mode"] = a.mode;
  if (!a.map_path.empty()) j["map_path"] = a.map_path;
  j["strength"] = a.strength;
  return j;
}

static ContentAdaptiveBlend AdaptiveFromJson(const json& j) {
  ContentAdaptiveBlend a;
  if (j.contains("enabled")) a.enabled = j.at("enabled").get<bool>();
  if (j.contains("mode")) a.mode = j.at("mode").get<std::string>();
  if (j.contains("map_path")) a.map_path = j.at("map_path").get<std::string>();
  if (j.contains("strength")) a.strength = j.at("strength").get<float>();
  return a;
}

static json ChannelToJson(const Channel& ch) {
  json j;
  j["id"] = ch.id;
  auto& output = j["output"];
  output["width"] = ch.output.width;
  output["height"] = ch.output.height;
  output["refresh"] = ch.output.refresh_hz;
  output["screen_index"] = ch.output.screen_index;
  output["fullscreen"] = ch.output.fullscreen;
  j["video_input"]["uri_or_path"] = ch.video_input.uri_or_path;

  auto& mesh = j["mesh"];
  mesh["format"] = ch.mesh.format;
  mesh["grid"] = json::array({ch.mesh.grid_w, ch.mesh.grid_h});
  mesh["path"] = ch.mesh.path;

  auto& blend = j["blend"];
  blend["path"] = ch.blend.path;
  blend["gamma"] = ch.blend.gamma;
  blend["mode"] = ch.blend.mode;
  blend["mb_low_lod"] = ch.blend.mb_low_lod;
  blend["mb_high_sharpness"] = ch.blend.mb_high_sharpness;
  blend["poisson_mix"] = ch.blend.poisson_mix;
  blend["content_adaptive"] = AdaptiveToJson(ch.blend.adaptive);
  json black;
  black["mask_path"] = ch.black.mask_path;
  black["lift"] = ch.black.lift;
  if (!ch.black.map_path.empty()) black["map_path"] = ch.black.map_path;
  black["gamma"] = ch.black.gamma;
  black["rolloff"] = ch.black.rolloff;
  j["black_level"] = black;
  j["photometric"] = PhotoToJson(ch.photo);
  j["color_correction"] = ColorToJson(ch.color);
  j["structured_light"] = SlToJson(ch.sl);
  j["coverage"] = CoverageToJson(ch.coverage);
  j["blend_gen"] = BlendGenToJson(ch.blend_gen);
  return j;
}

static Channel ChannelFromJson(const json& j) {
  Channel ch;
  if (!j.contains("id")) throw std::runtime_error("channel.id is missing");
  ch.id = j.at("id").get<std::string>();

  if (j.contains("output")) {
    const auto& o = j.at("output");
    if (o.contains("width")) ch.output.width = o.at("width").get<int>();
    if (o.contains("height")) ch.output.height = o.at("height").get<int>();
    if (o.contains("refresh")) ch.output.refresh_hz = o.at("refresh").get<int>();
    if (o.contains("screen_index")) ch.output.screen_index = o.at("screen_index").get<int>();
    if (o.contains("fullscreen")) ch.output.fullscreen = o.at("fullscreen").get<bool>();
  }
  if (j.contains("video_input")) {
    const auto& vi = j.at("video_input");
    if (vi.contains("uri_or_path")) ch.video_input.uri_or_path = vi.at("uri_or_path").get<std::string>();
  }

  if (!j.contains("mesh")) throw std::runtime_error("channel.mesh is missing");
  const auto& m = j.at("mesh");
  if (m.contains("format")) ch.mesh.format = m.at("format").get<std::string>();
  if (m.contains("grid") && m.at("grid").is_array() && m.at("grid").size() == 2) {
    ch.mesh.grid_w = m.at("grid")[0].get<int>();
    ch.mesh.grid_h = m.at("grid")[1].get<int>();
  }
  if (m.contains("path")) ch.mesh.path = m.at("path").get<std::string>();

  if (j.contains("blend")) {
    const auto& b = j.at("blend");
    if (b.contains("path")) ch.blend.path = b.at("path").get<std::string>();
    if (b.contains("gamma")) ch.blend.gamma = b.at("gamma").get<float>();
    if (b.contains("mode")) ch.blend.mode = b.at("mode").get<std::string>();
    if (b.contains("mb_low_lod")) ch.blend.mb_low_lod = b.at("mb_low_lod").get<float>();
    if (b.contains("mb_high_sharpness")) ch.blend.mb_high_sharpness = b.at("mb_high_sharpness").get<float>();
    if (b.contains("poisson_mix")) ch.blend.poisson_mix = b.at("poisson_mix").get<float>();
    if (b.contains("content_adaptive")) ch.blend.adaptive = AdaptiveFromJson(b.at("content_adaptive"));
  }
  if (j.contains("black_level")) {
    const auto& bl = j.at("black_level");
    if (bl.contains("mask_path")) ch.black.mask_path = bl.at("mask_path").get<std::string>();
    if (bl.contains("lift")) ch.black.lift = bl.at("lift").get<float>();
    if (bl.contains("map_path")) ch.black.map_path = bl.at("map_path").get<std::string>();
    if (bl.contains("gamma")) ch.black.gamma = bl.at("gamma").get<float>();
    if (bl.contains("rolloff")) ch.black.rolloff = bl.at("rolloff").get<float>();
  }

if (j.contains("photometric")) {
  ch.photo = PhotoFromJson(j.at("photometric"));
}
if (j.contains("color_correction")) {
  ch.color = ColorFromJson(j.at("color_correction"));
}
if (j.contains("structured_light")) {
  ch.sl = SlFromJson(j.at("structured_light"));
}


  if (j.contains("coverage")) {
    ch.coverage = CoverageFromJson(j.at("coverage"));
  }
  if (j.contains("blend_gen")) {
    ch.blend_gen = BlendGenFromJson(j.at("blend_gen"));
  }

  return ch;
}

std::filesystem::path ProjectIO::ProjectJsonPath(const std::filesystem::path& projectDir) {
  return projectDir / kProjectJsonName;
}

void ProjectIO::ValidateOrThrow(const Project& p) {
  if (p.schema_version != kSchemaVersion) {
    throw std::runtime_error("Unsupported schema_version: " + std::to_string(p.schema_version));
  }
  if (p.project_name.empty()) throw std::runtime_error("project_name is empty");
  if (p.preview_horizontal_overlap &&
      !(*p.preview_horizontal_overlap >= 0.0f && *p.preview_horizontal_overlap < 1.0f)) {
    throw std::runtime_error("preview_horizontal_overlap must be in [0, 1)");
  }
  if (p.channels.empty()) throw std::runtime_error("channels is empty");
  for (const auto& ch : p.channels) {
    if (ch.id.empty()) throw std::runtime_error("channel.id is empty");
    if (ch.mesh.grid_w < 2 || ch.mesh.grid_h < 2) throw std::runtime_error("mesh grid too small");
    if (ch.mesh.path.empty()) throw std::runtime_error("channel.mesh.path is empty");
    if (ch.blend.gamma <= 0.0f) throw std::runtime_error("blend.gamma must be > 0");
    if (ch.blend.mb_low_lod < 0.0f) throw std::runtime_error("blend.mb_low_lod must be >= 0");
    if (ch.blend.mb_high_sharpness <= 0.0f) throw std::runtime_error("blend.mb_high_sharpness must be > 0");
    if (ch.blend.poisson_mix < 0.0f) throw std::runtime_error("blend.poisson_mix must be >= 0");
    if (ch.blend.adaptive.strength < 0.0f) throw std::runtime_error("blend.content_adaptive.strength must be >= 0");
    if (ch.black.lift < 0.0f) throw std::runtime_error("black_level.lift must be >= 0");
    if (ch.black.gamma <= 0.0f) throw std::runtime_error("black_level.gamma must be > 0");
    if (ch.black.rolloff < 0.0f) throw std::runtime_error("black_level.rolloff must be >= 0");
    if (ch.color.lut3d_size < 2) throw std::runtime_error("color_correction.lut3d_size must be >= 2");
    if (ch.blend_gen.ramp_px < 1) throw std::runtime_error("blend_gen.ramp_px must be >= 1");
    if (ch.blend_gen.priority < 0.0f) throw std::runtime_error("blend_gen.priority must be >= 0");
  }
}

void ProjectIO::EnsureProjectFolders(const std::filesystem::path& projectDir, const Project& project) {
  std::filesystem::create_directories(projectDir);
  std::filesystem::create_directories(projectDir / "channels");
  for (const auto& ch : project.channels) {
    std::filesystem::create_directories(projectDir / "channels" / ch.id);
  }
}

Project ProjectIO::LoadFromDir(const std::filesystem::path& projectDir) {
  const auto jsonPath = ProjectJsonPath(projectDir);
  std::ifstream in(jsonPath);
  if (!in.is_open()) {
    throw std::runtime_error("Failed to open: " + jsonPath.string());
  }
  json j;
  in >> j;
  MigrateProjectJson(j);

  Project p;
  p.schema_version = j.value("schema_version", kSchemaVersion);
  p.project_name = j.value("project_name", "untitled");
  p.created_utc = j.value("created_utc", NowUtcIso8601());
  p.modified_utc = j.value("modified_utc", p.created_utc);

  if (!j.contains("surface")) throw std::runtime_error("surface is missing");
  p.surface = SurfaceFromJson(j.at("surface"));

  if (j.contains("content_model")) p.content = ContentFromJson(j.at("content_model"));
  if (j.contains("preview_horizontal_overlap")) {
    p.preview_horizontal_overlap = j.at("preview_horizontal_overlap").get<float>();
  }

  if (!j.contains("channels") || !j.at("channels").is_array()) {
    throw std::runtime_error("channels array missing/invalid");
  }
  p.channels.clear();
  for (const auto& cj : j.at("channels")) {
    p.channels.push_back(ChannelFromJson(cj));
  }

  ValidateOrThrow(p);
  return p;
}

void ProjectIO::SaveToDir(const std::filesystem::path& projectDir, const Project& project) {
  ValidateOrThrow(project);
  EnsureProjectFolders(projectDir, project);

  json j;
  j["schema_version"] = kSchemaVersion;
  j["project_name"] = project.project_name;
  j["created_utc"] = project.created_utc;
  if (!project.modified_utc.empty()) {
    j["modified_utc"] = project.modified_utc;
  } else {
    j["modified_utc"] = NowUtcIso8601();
  }
  j["surface"] = SurfaceToJson(project.surface);
  j["content_model"] = ContentToJson(project.content);
  if (project.preview_horizontal_overlap) {
    j["preview_horizontal_overlap"] = *project.preview_horizontal_overlap;
  }

  json chs = json::array();
  for (const auto& ch : project.channels) {
    chs.push_back(ChannelToJson(ch));
  }
  j["channels"] = chs;

  const auto jsonPath = ProjectJsonPath(projectDir);
  auto stagingName = (projectDir / ".cir-save-XXXXXX").string();
  if (!mkdtemp(stagingName.data())) {
    throw std::runtime_error("Failed to stage project in: " + projectDir.string());
  }
  const std::filesystem::path stagingDir(stagingName);
  const auto stagedJson = ProjectJsonPath(stagingDir);
  try {
    std::ofstream out(stagedJson);
    out << j.dump(2) << '\n';
    out.close();
    if (!out) throw std::runtime_error("Failed to write: " + jsonPath.string());
    std::error_code statusError;
    const auto previous = std::filesystem::status(jsonPath, statusError);
    if (statusError && statusError != std::errc::no_such_file_or_directory) {
      throw std::filesystem::filesystem_error("Failed to read project permissions", jsonPath, statusError);
    }
    if (std::filesystem::is_regular_file(previous)) {
      std::filesystem::permissions(stagedJson, previous.permissions());
    }
    std::filesystem::rename(stagedJson, jsonPath);
  } catch (...) {
    std::error_code cleanupError;
    std::filesystem::remove(stagedJson, cleanupError);
    std::filesystem::remove(stagingDir, cleanupError);
    throw;
  }
  std::error_code cleanupError;
  std::filesystem::remove(stagingDir, cleanupError);
}

ProjectIO::BundleReport ProjectIO::ExportRuntimeBundle(const std::filesystem::path& projectDir,
                                                       const Project& project,
                                                       const std::filesystem::path& bundleDir) {
  ValidateOrThrow(project);

  BundleReport report;
  report.output_dir = bundleDir;

  auto copyRel = [&](const std::string& relPath) {
    if (relPath.empty()) return;
    const auto src = projectDir / relPath;
    const auto dst = bundleDir / relPath;
    if (!std::filesystem::exists(src)) {
      report.missing_files.push_back(src);
      return;
    }
    if (std::filesystem::exists(dst) && std::filesystem::equivalent(src, dst)) {
      return;
    }
    std::filesystem::create_directories(dst.parent_path());
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing);
    report.copied_files.push_back(dst);
  };

  for (const auto& ch : project.channels) {
    copyRel(ch.mesh.path);
    copyRel(ch.blend.path);
    copyRel(ch.blend.adaptive.map_path);
    copyRel(ch.black.mask_path);
    copyRel(ch.black.map_path);
    copyRel(ch.photo.gain_path);
    copyRel(ch.color.lut_path);
    copyRel(ch.color.lut3d_path);
    copyRel(ch.sl.baseline_path);
  }

  SaveToDir(bundleDir, project);
  return report;
}

} // namespace cir
