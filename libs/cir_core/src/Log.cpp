#include <cir/Log.hpp>
#include <cir/Types.hpp>

#include <cstdio>

namespace cir {

static std::filesystem::path SuffixPath(const std::filesystem::path& base, int idx) {
  if (idx <= 0) return base;
  return std::filesystem::path(base.string() + "." + std::to_string(idx));
}

RotatingLog::RotatingLog(const std::filesystem::path& path, size_t maxBytes, int maxFiles) {
  Open(path, maxBytes, maxFiles);
}

void RotatingLog::Open(const std::filesystem::path& path, size_t maxBytes, int maxFiles) {
  std::lock_guard<std::mutex> lk(m_mutex);
  m_path = path;
  m_maxBytes = maxBytes;
  m_maxFiles = std::max(1, maxFiles);

  if (m_out.is_open()) m_out.close();

  if (!m_path.empty()) {
    std::filesystem::create_directories(m_path.parent_path());
    std::error_code ec;
    if (std::filesystem::exists(m_path, ec)) {
      const auto sz = std::filesystem::file_size(m_path, ec);
      m_size = ec ? 0 : (size_t)sz;
    } else {
      m_size = 0;
    }
    m_out.open(m_path, std::ios::app);
  }
}

std::string RotatingLog::levelTag(LogLevel level) const {
  switch (level) {
    case LogLevel::Info: return "INFO";
    case LogLevel::Warning: return "WARN";
    case LogLevel::Error: return "ERROR";
    default: return "INFO";
  }
}

void RotatingLog::rotateIfNeeded(size_t incomingBytes) {
  if (m_maxBytes == 0 || m_path.empty()) return;
  if (m_size + incomingBytes <= m_maxBytes) return;

  if (m_out.is_open()) m_out.close();

  for (int i = m_maxFiles - 1; i >= 1; --i) {
    const auto src = SuffixPath(m_path, i);
    const auto dst = SuffixPath(m_path, i + 1);
    std::error_code ec;
    if (std::filesystem::exists(src, ec)) {
      std::filesystem::rename(src, dst, ec);
    }
  }

  {
    std::error_code ec;
    if (std::filesystem::exists(m_path, ec)) {
      std::filesystem::rename(m_path, SuffixPath(m_path, 1), ec);
    }
  }

  m_size = 0;
  m_out.open(m_path, std::ios::app);
}

void RotatingLog::Write(LogLevel level, const std::string& msg) {
  std::lock_guard<std::mutex> lk(m_mutex);
  if (m_path.empty()) return;
  if (!m_out.is_open()) {
    m_out.open(m_path, std::ios::app);
  }
  const std::string line = NowUtcIso8601() + " [" + levelTag(level) + "] " + msg + "\n";
  rotateIfNeeded(line.size());
  if (!m_out.is_open()) return;
  m_out << line;
  m_size += line.size();
}

void RotatingLog::Flush() {
  std::lock_guard<std::mutex> lk(m_mutex);
  if (m_out.is_open()) m_out.flush();
}

} // namespace cir
