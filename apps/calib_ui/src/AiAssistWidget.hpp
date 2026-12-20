#pragma once
#include <QWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QDoubleSpinBox>
#include <QListWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QProgressBar>
#include <optional>
#include <filesystem>
#include <string>
#include <thread>
#include <atomic>

#include <cir/Types.hpp>
#include <cir/Mesh.hpp>

namespace calib_ui {

// Optional AI refinement tools.
// This is intentionally model-agnostic: you provide your own ONNX model(s).
class AiAssistWidget : public QWidget {
  Q_OBJECT
public:
  explicit AiAssistWidget(QWidget* parent=nullptr);
  ~AiAssistWidget() override;

  void setProject(const cir::Project& p, const std::vector<cir::Mesh>& meshes);
  void setProjectDir(const std::filesystem::path& dir);

signals:
  void projectUpdated(const cir::Project& updatedProject, const std::vector<cir::Mesh>& meshes);

private slots:
  void onBrowseMeshModel();
  void onBrowseBlendModel();
  void onRunMeshRefine();
  void onRunBlendRefine();
  void onCancel();

private:
  struct MeshRefineRunOptions {
    std::filesystem::path modelPath;
    std::string inputName;
    std::string outputName;
    std::string edgeInputName;
    std::filesystem::path edgePath;
    bool concatEdge = false;
    float strength = 1.0f;
  };

  struct BlendRefineRunOptions {
    std::filesystem::path modelPath;
    std::string inputName;
    std::string outputName;
    int outputMode = 0;
    std::filesystem::path adaptivePath;
  };

  void setUiBusy(bool busy);
  static bool shouldSaveProjectAfterRun(int processedChannels, bool cancelled);

  void logLine(const QString& s);
  std::vector<int> selectedChannelIndices() const;

  void runMeshRefineWorker(std::vector<int> indices,
                           std::filesystem::path projectDir,
                           cir::Project project,
                           std::vector<cir::Mesh> meshes,
                           MeshRefineRunOptions options);
  void runBlendRefineWorker(std::vector<int> indices,
                            std::filesystem::path projectDir,
                            cir::Project project,
                            std::vector<cir::Mesh> meshes,
                            BlendRefineRunOptions options);

private:
  cir::Project m_project{};
  std::vector<cir::Mesh> m_meshes;
  std::optional<std::filesystem::path> m_projectDir;

  QListWidget* m_channelList = nullptr;

  // Mesh refine UI
  QLineEdit* m_meshModelPath = nullptr;
  QLineEdit* m_meshInputName = nullptr;
  QLineEdit* m_meshOutputName = nullptr;
  QLineEdit* m_meshEdgePath = nullptr;
  QLineEdit* m_meshEdgeInputName = nullptr;
  QCheckBox* m_meshEdgeConcat = nullptr;
  QDoubleSpinBox* m_meshStrength = nullptr;
  QPushButton* m_btnMeshBrowse = nullptr;
  QPushButton* m_btnMeshRun = nullptr;

  // Blend refine UI
  QLineEdit* m_blendModelPath = nullptr;
  QLineEdit* m_blendInputName = nullptr;
  QLineEdit* m_blendOutputName = nullptr;
  QComboBox* m_blendOutputMode = nullptr;
  QLineEdit* m_blendAdaptivePath = nullptr;
  QPushButton* m_btnBlendBrowse = nullptr;
  QPushButton* m_btnBlendRun = nullptr;

  QProgressBar* m_progress = nullptr;
  QPushButton* m_btnCancel = nullptr;
  QPlainTextEdit* m_log = nullptr;

  std::thread m_worker;
  std::atomic<bool> m_running{false};
  std::atomic<bool> m_cancel{false};
};

} // namespace calib_ui
