#pragma once

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QGuiApplication>
#include <QPalette>
#include <QScreen>
#include <QScrollArea>
#include <QWidget>

namespace cir::ui {

inline QScrollArea* scrollWorkspacePanel(QWidget* panel) {
  auto* scroll = new QScrollArea;
  scroll->setProperty("workspacePanel", true);
  scroll->setWidgetResizable(true);
  scroll->setWidget(panel);
  return scroll;
}

inline void applyWorkspaceStyle(QApplication& app) {
  QApplication::setStyle("Fusion");
  auto palette = app.palette();
  palette.setColor(QPalette::Window, QColor("#edf1f6"));
  palette.setColor(QPalette::WindowText, QColor("#17283b"));
  palette.setColor(QPalette::Base, QColor("#ffffff"));
  palette.setColor(QPalette::AlternateBase, QColor("#f4f7fb"));
  palette.setColor(QPalette::Text, QColor("#17283b"));
  palette.setColor(QPalette::Button, QColor("#ffffff"));
  palette.setColor(QPalette::ButtonText, QColor("#213951"));
  palette.setColor(QPalette::Highlight, QColor("#1b59a6"));
  palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
  app.setPalette(palette);

  QFile stylesheet(":/styles/workspace.qss");
  if (stylesheet.open(QIODevice::ReadOnly)) {
    app.setStyleSheet(QString::fromUtf8(stylesheet.readAll()));
  }
}

inline void sizeWorkspace(QWidget& window, const QSize& preferred) {
  const auto* screen = QGuiApplication::primaryScreen();
  if (!screen) {
    window.resize(preferred);
    return;
  }

  const auto available = screen->availableGeometry().adjusted(12, 24, -12, -12);
  window.resize(preferred.boundedTo(available.size()));
  window.move(available.center() - QPoint(window.width() / 2, window.height() / 2));
}

} // namespace cir::ui
