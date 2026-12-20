#pragma once
#include <QMainWindow>
#include <memory>
#include <filesystem>
#include <optional>

#include <cir/Types.hpp>

namespace cir::video { class GstVideoSource; }

namespace runtime_player {

class WarpView;

// Full-screen (or windowed) output window for one channel.
// Used in Phase 8 multi-output / multi-projector.
class ChannelOutputWindow : public QMainWindow {
  Q_OBJECT
public:
  explicit ChannelOutputWindow(QWidget* parent = nullptr);
  ~ChannelOutputWindow() override = default;

  void setChannelIndex(int idx) { m_channelIndex = idx; }
  int channelIndex() const { return m_channelIndex; }

  WarpView* view() const { return m_view; }

  // Configure from project/channel resources.
  void configure(const std::filesystem::path& projectDir,
                 const cir::Channel& ch,
                 const std::shared_ptr<cir::video::GstVideoSource>& video,
                 float globalBrightness);

  // Apply current channel output placement.
  // If screen_index >= 0 and that screen exists, move to that screen.
  // If fullscreen is true -> showFullScreen().
  void applyOutputBinding(const cir::OutputInfo& out);

signals:
  void windowClosed(int channelIndex);

protected:
  void closeEvent(QCloseEvent* ev) override;

private:
  int m_channelIndex = -1;
  std::optional<std::filesystem::path> m_projectDir;
  cir::Channel m_channel{};
  std::shared_ptr<cir::video::GstVideoSource> m_video;

  WarpView* m_view = nullptr;
};

} // namespace runtime_player
