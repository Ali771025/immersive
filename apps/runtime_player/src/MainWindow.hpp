#pragma once
#include <QElapsedTimer>
#include <QMainWindow>
#include <optional>
#include <filesystem>
#include <vector>
#include <memory>
#include <cir/Types.hpp>
#include <cir/Mesh.hpp>
#include <cir/Log.hpp>
#include <cir/video/GstVideoSource.hpp>
#include <cir/video/PipelineBuilder.hpp>

#include "ChannelOutputWindow.hpp"

class QTabWidget;
class QDoubleSpinBox;
class QCheckBox;
class QLabel;
class QComboBox;
class QLineEdit;
class QTableWidget;
class QPushButton;
class QSpinBox;
class QFileSystemWatcher;
class QTimer;
class QTableWidgetItem;
class QDockWidget;

namespace runtime_player {

class WarpView;
class MultiPreviewWidget;
class MeshEditor2DWidget;
class MeshEditor3DWidget;

class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  MainWindow(const std::optional<std::filesystem::path>& openAtStart,
             bool watchFiles);
  ~MainWindow() override = default;
  void openSingleUsbDemo();

private slots:
  void onOpenProject();
  void onReloadProject();
  void onTabChanged(int idx);

  void onGlobalBrightnessChanged(double v);
  void onBlendGammaChanged(double v);
  void onBlendModeChanged(int idx);
  void onMbLowLodChanged(double v);
  void onMbHighSharpnessChanged(double v);
  void onPoissonMixChanged(double v);
  void onBlackLiftChanged(double v);
  void onChannelEnabledChanged(int state);

  void onVideoStart();
  void onVideoStop();
  void onVideoTypeChanged(int);

  void onRenderTick();

  void onWatchTriggered();
  void onWatcherFileChanged(const QString&);

  void onUpdateFpsTick();

  void onOpenOutputs();
  void onCloseOutputs();
  void onOutputsTableChanged();
  void onOutputWindowClosed(int channelIndex);
  void onSaveOutputLayoutToProject();
  void onMeshEditorChannelChanged(int idx);
  void onMeshEditorMeshEdited(const cir::Mesh& mesh);
  void onMeshEditorSave();
  void onMeshEditorReload();

private:
  void createMenus();
  QDockWidget* createControlsDock();
  QDockWidget* createVideoDock();
  void createOutputsTab();
  bool loadSampleProject(const std::filesystem::path& name);
  void arrangeWindowedOutputs();
  void createMeshEditorTab();

  void rebuildOutputsUi();
  void applyOutputBindingsToWindows();

  void loadProjectDir(const std::filesystem::path& dir);
  void rebuildViewsFromProject();
  WarpView* currentView() const;

  void refreshControlsFromCurrent();
  void applyControlsToCurrent();
  void updateBlendModeUi();

  void refreshMultiPreview();
  int tabIndexToChannel(int tabIdx) const;
  int channelToTabIndex(int channelIdx) const;
  void refreshMeshEditorChannels();
  void setMeshEditorChannel(int channelIdx);

  void setupWatcher();
  void refreshWatcherPaths();

  void initLogForProject();
  void logLine(cir::LogLevel level, const std::string& msg);

  cir::video::SourceConfig currentSourceConfig() const;
  cir::video::SourceConfig sourceConfigForChannel(int channelIdx) const;
  std::shared_ptr<cir::video::GstVideoSource> channelVideo(int channelIdx) const;
  std::vector<std::shared_ptr<cir::video::GstVideoSource>> channelVideos() const;
  std::shared_ptr<cir::video::GstVideoSource> primaryVideo() const;
  bool anyVideoRunning() const;
  void ensureVideoSlots();
  void setVideoStatus(const QString& s);

  std::optional<std::filesystem::path> m_projectDir;
  cir::Project m_project{};
  // Runtime-only state per channel
  std::vector<bool> m_runtimeEnabled;
  QTabWidget* m_tabs = nullptr;
  QWidget* m_multiTab = nullptr;
  QComboBox* m_previewLayout = nullptr;
  MultiPreviewWidget* m_multiPreview = nullptr;
  QWidget* m_meshEditTab = nullptr;
  QWidget* m_outputsTab = nullptr;
  QComboBox* m_meshEditChannel = nullptr;
  MeshEditor2DWidget* m_meshEdit2D = nullptr;
  MeshEditor3DWidget* m_meshEdit3D = nullptr;
  QPushButton* m_meshEditSave = nullptr;
  QPushButton* m_meshEditReload = nullptr;
  QLabel* m_meshEditInfo = nullptr;
  std::vector<cir::Mesh> m_channelMeshes;

  // Controls dock
  QDoubleSpinBox* m_globalBrightness = nullptr;
  QDoubleSpinBox* m_blendGamma = nullptr;
  QComboBox* m_blendMode = nullptr;
  QDoubleSpinBox* m_mbLowLod = nullptr;
  QDoubleSpinBox* m_mbHighSharpness = nullptr;
  QDoubleSpinBox* m_poissonMix = nullptr;
  QDoubleSpinBox* m_blackLift = nullptr;
  QCheckBox* m_channelEnabled = nullptr;
  QLabel* m_projectLabel = nullptr;

  // Outputs dock
  QTableWidget* m_outputsTable = nullptr;
  QPushButton* m_btnOpenOutputs = nullptr;
  QPushButton* m_btnCloseOutputs = nullptr;
  QPushButton* m_btnSaveOutputLayout = nullptr;
  QPushButton* m_btnOpenProjectFromOutputs = nullptr;
  QPushButton* m_btnLoadThreeUsbSample = nullptr;
  std::vector<std::unique_ptr<ChannelOutputWindow>> m_outputWindows;

  // Video dock
  QComboBox* m_sourceType = nullptr;
  QLineEdit* m_sourceUri = nullptr;
  QLineEdit* m_customPipeline = nullptr;
  QSpinBox* m_camW = nullptr;
  QSpinBox* m_camH = nullptr;
  QSpinBox* m_camFps = nullptr;
  QSpinBox* m_rtspLatency = nullptr;
  QCheckBox* m_preferNvidia = nullptr;
  QCheckBox* m_preferHdr = nullptr;
  QPushButton* m_btnStart = nullptr;
  QPushButton* m_btnStop = nullptr;
  QLabel* m_videoStatus = nullptr;
  QLabel* m_fpsLabel = nullptr;
  QComboBox* m_overlayMode = nullptr;

  // Video backends (one source per channel)
  std::vector<std::shared_ptr<cir::video::GstVideoSource>> m_videos;

  // Global state
  float m_globalBrightnessValue = 1.0f;

  // Watcher
  bool m_watchFiles = false;
  QFileSystemWatcher* m_watcher = nullptr;
  QTimer* m_watchDebounce = nullptr;

  // FPS monitor
  QTimer* m_fpsTimer = nullptr;
  QElapsedTimer m_fpsElapsed;
  std::vector<uint64_t> m_lastFrames;
  std::vector<int> m_noFrameStreak;

  std::unique_ptr<cir::RotatingLog> m_log;
};

} // namespace runtime_player
