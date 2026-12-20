#pragma once
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace cir {

enum class LogLevel {
  Info = 0,
  Warning = 1,
  Error = 2
};

class RotatingLog {
public:
  RotatingLog() = default;
  RotatingLog(const std::filesystem::path& path, size_t maxBytes, int maxFiles);

  void Open(const std::filesystem::path& path, size_t maxBytes, int maxFiles);
  void Write(LogLevel level, const std::string& msg);
  void Flush();

  const std::filesystem::path& path() const { return m_path; }

private:
  void rotateIfNeeded(size_t incomingBytes);
  std::string levelTag(LogLevel level) const;

  std::filesystem::path m_path;
  size_t m_maxBytes = 0;
  int m_maxFiles = 0;
  std::ofstream m_out;
  std::mutex m_mutex;
  size_t m_size = 0;
};

} // namespace cir
