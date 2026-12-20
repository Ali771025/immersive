#pragma once
#include <QMainWindow>
#include <optional>
#include <filesystem>
#include <vector>
#include <cir/Types.hpp>
#include <cir/Mesh.hpp>
#include "MeshPreviewWindow.hpp"
#include "MeshPreviewController.hpp"

class QTabWidget;
class QComboBox;

namespace calib_ui {

class ProjectEditorWidget;
class MeshEditorWidget;
class MeshEditor3DWidget;
class BlendMaskToolWidget;
class BlendMultiProjectorWidget;
class AutoAssistWidget;
class RealtimeCalibWidget;
class StructuredLightWidget;
class AiAssistWidget;
//class MeshPreviewController;
class MainWindow : public QMainWindow {
  Q_OBJECT
public:
  MainWindow();
  ~MainWindow() override = default;

private slots:
  void onNewProject();
  void onOpenProject();
  void onSave();
  void onSaveAs();
  void onExportRuntimeBundle();
  void onGenerateDefaultMesh();
  void onApplyToRuntime();
  void onFinalizeAndRun();
void onMeshChangedLive();
    void onOpenLivePreviews();
  void onProjectChanged();
  void onMeshChanged();
  void onBlendToolChanged();

private:
  void createMenus();
  bool maybeSave();
      void openPreviews();
  bool saveToDir(const std::filesystem::path& dir);
  void loadFromDir(const std::filesystem::path& dir);
  void setCurrentProjectDir(const std::filesystem::path& dir);
  void updateWindowTitle();
  void setDirty(bool dirty);

  void syncWidgetsFromProject();
  void syncProjectFromWidgets();
    std::vector<calib_ui::MeshPreviewWindow*> m_previewWindows;
  std::optional<std::filesystem::path> m_projectDir;
  cir::Project m_project{};
  std::vector<cir::Mesh> m_meshes;  // per-channel meshes (aligned with m_project.channels)
  int m_activeChannelIdx = 0;
  
  bool m_dirty = false;
  bool m_syncBlendGammaFromTool = false;
// اضافه کردن به بخش private members:
QComboBox* m_screenCombo = nullptr;
  QTabWidget* m_tabs = nullptr;
  ProjectEditorWidget* m_projectEditor = nullptr;
  MeshEditorWidget* m_meshEditor = nullptr;
  MeshEditor3DWidget* m_meshEditor3D = nullptr;
  BlendMaskToolWidget* m_blendTool = nullptr;
  BlendMultiProjectorWidget* m_blendMulti = nullptr;
  AutoAssistWidget* m_autoAssist = nullptr;
  RealtimeCalibWidget* m_realtimeCalib = nullptr;
  StructuredLightWidget* m_structuredLight = nullptr;
  AiAssistWidget* m_aiAssist = nullptr;
  MeshPreviewController* m_previewController = nullptr;

  QComboBox* m_channelCombo = nullptr;
};

} // namespace calib_ui
