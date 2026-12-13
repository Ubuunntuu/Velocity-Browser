#include <QDir>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "fetchmonitor.h"

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  app.setApplicationName("VELOCITY Fetch Monitor");
  app.setDesktopFileName("velocity-fetch-monitor");

  QString root = qEnvironmentVariable("VELOCITY_CHROMIUM_ROOT", QDir::homePath() + "/chromium");
  QString repo = QStringLiteral(VELOCITY_REPO_DIR);
  QString log = argc > 1 ? QString::fromLocal8Bit(argv[1]) : repo + "/logs/bootstrap.log";
  FetchMonitor mon(root, log, 42.0);

  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty("monitor", &mon);
  engine.loadFromModule("FetchMonitor", "Main");
  if (engine.rootObjects().isEmpty()) return 1;
  return app.exec();
}
