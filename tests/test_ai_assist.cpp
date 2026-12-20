#include <cir/Mesh.hpp>
#include <cir/Types.hpp>

#include <QApplication>

#include <cstdlib>
#include <iostream>
#include <string>

#define private public
#include "AiAssistWidget.hpp"
#undef private

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

static cir::Project makeProjectWithChannels(int n) {
  cir::Project p;
  for (int i = 0; i < n; ++i) {
    cir::Channel ch;
    ch.id = std::string("P") + std::to_string(i);
    ch.output.screen_index = i;
    p.channels.push_back(ch);
  }
  return p;
}

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));
  QApplication app(argc, argv);

  calib_ui::AiAssistWidget w;
  w.setProject(makeProjectWithChannels(2), {});

  require(!w.m_running.load(), "widget should start idle");
  require(w.m_btnMeshRun && w.m_btnMeshRun->isEnabled(), "mesh run should be enabled while idle");
  require(w.m_btnBlendRun && w.m_btnBlendRun->isEnabled(), "blend run should be enabled while idle");
  require(w.m_btnCancel && !w.m_btnCancel->isEnabled(), "cancel should be disabled while idle");

  w.setUiBusy(true);
  require(!w.m_btnMeshRun->isEnabled(), "mesh run should disable while busy");
  require(!w.m_btnBlendRun->isEnabled(), "blend run should disable while busy");
  require(w.m_btnCancel->isEnabled(), "cancel should enable while busy");
  require(!w.m_meshModelPath->isEnabled(), "mesh model path should disable while busy");
  require(!w.m_blendModelPath->isEnabled(), "blend model path should disable while busy");
  require(!w.m_channelList->isEnabled(), "channel list should disable while busy");

  w.setUiBusy(false);
  require(w.m_btnMeshRun->isEnabled(), "mesh run should re-enable after busy");
  require(w.m_btnBlendRun->isEnabled(), "blend run should re-enable after busy");
  require(!w.m_btnCancel->isEnabled(), "cancel should disable after busy");
  require(w.m_meshModelPath->isEnabled(), "mesh model path should re-enable after busy");
  require(w.m_blendModelPath->isEnabled(), "blend model path should re-enable after busy");
  require(w.m_channelList->isEnabled(), "channel list should re-enable after busy");

  require(!calib_ui::AiAssistWidget::shouldSaveProjectAfterRun(0, false),
          "must not save when no channels processed");
  require(!calib_ui::AiAssistWidget::shouldSaveProjectAfterRun(0, true),
          "must not save when canceled before processing any channel");
  require(calib_ui::AiAssistWidget::shouldSaveProjectAfterRun(1, true),
          "must save on cancel after partial progress");
  require(calib_ui::AiAssistWidget::shouldSaveProjectAfterRun(2, false),
          "must save when processing succeeds");

  std::cout << "cir_tests.ai_assist OK\n";
  return 0;
}
